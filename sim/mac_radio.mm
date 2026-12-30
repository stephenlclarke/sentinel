#import <CoreBluetooth/CoreBluetooth.h>
#import <AppKit/AppKit.h>
#import <CoreLocation/CoreLocation.h>
#import <CoreWLAN/CoreWLAN.h>
#import <CommonCrypto/CommonHMAC.h>
#include "journal.h"
#include <cmath>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>

namespace {
using namespace mac;
using watch::Phase;

enum class Stage { Idle, BluetoothAccess, Listening, LocationAccess, Wifi, Fix, Done };
Stage stage = Stage::Idle;
uint64_t deadline;
unsigned attempt;
bool locating;
uint8_t key[32];
bool keyed;
watch::Stop pending;
Results found;
const char *issue;
const char *btDenied = "Bluetooth access denied";
const char *locationDenied = "Wi-Fi needs Location Services";

uint64_t millis() { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1000000; }

uint64_t token(NSString *identifier) {
    const char *bytes = identifier.UTF8String;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CCHmac(kCCHmacAlgSHA256, key, sizeof key, bytes, std::strlen(bytes), digest);
    uint64_t result;
    std::memcpy(&result, digest, sizeof result);
    return result;
}

// Keep the original Unicode name in the journal, excluding control characters.
std::string displayName(NSString *name) {
    if (!name.length) return {};
    NSString *clean = [[name componentsSeparatedByCharactersInSet:
        NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
    return clean.UTF8String ?: "";
}

std::string bleInfo(NSDictionary *data) {
    NSMutableArray *fields = [NSMutableArray array];
    NSNumber *connectable = data[CBAdvertisementDataIsConnectable];
    if (connectable) [fields addObject:connectable.boolValue ? @"Connectable" : @"Broadcast"];
    NSNumber *tx = data[CBAdvertisementDataTxPowerLevelKey];
    if (tx) [fields addObject:[NSString stringWithFormat:@"TX %@ dBm", tx]];
    NSData *manufacturer = data[CBAdvertisementDataManufacturerDataKey];
    if (manufacturer.length >= 2) {
        const auto *bytes = static_cast<const uint8_t *>(manufacturer.bytes);
        [fields addObject:[NSString stringWithFormat:@"Company %04X", bytes[0] | (bytes[1] << 8)]];
    }
    for (CBUUID *service in data[CBAdvertisementDataServiceUUIDsKey])
        [fields addObject:service.UUIDString];
    return displayName([fields componentsJoinedByString:@" / "]);
}

std::string wifiInfo(CWNetwork *ap) {
    NSString *band = @"Unknown band";
    switch (ap.wlanChannel.channelBand) {
        case kCWChannelBand2GHz: band = @"2.4 GHz"; break;
        case kCWChannelBand5GHz: band = @"5 GHz"; break;
        case kCWChannelBand6GHz: band = @"6 GHz"; break;
        default: break;
    }
    return displayName([NSString stringWithFormat:@"%@ / Ch %ld / Noise %ld dBm / %@",
        band, (long)ap.wlanChannel.channelNumber, (long)ap.noiseMeasurement, ap.countryCode ?: @"-"]);
}

int strength(NSInteger dbm) {
    return dbm < 0 && dbm >= -127 ? int(dbm) : 0;
}
}  // namespace

@interface SentinelObserver : NSObject<CBCentralManagerDelegate, CLLocationManagerDelegate>
@end

@implementation SentinelObserver
- (void)centralManagerDidUpdateState:(CBCentralManager *)central {
    // State transitions are consumed on the main thread in poll().
    if (stage == Stage::Listening && central.state != CBManagerStatePoweredOn)
        found.bleIssue = "Bluetooth interrupted";
}

- (void)centralManager:(CBCentralManager *)central didDiscoverPeripheral:(CBPeripheral *)device
     advertisementData:(NSDictionary<NSString *, id> *)data RSSI:(NSNumber *)rssi {
    if (stage != Stage::Listening) return;
    NSString *name = data[CBAdvertisementDataLocalNameKey];
    add(pending.ble, found.ble, {token(device.identifier.UUIDString), displayName(name),
                                 strength(rssi.integerValue), 0, bleInfo(data), std::time(nullptr)});
}

- (void)locationManager:(CLLocationManager *)manager didUpdateLocations:(NSArray<CLLocation *> *)locations {
    if (!locating) return;
    CLLocation *fix = locations.lastObject;
    if (fix && fix.horizontalAccuracy >= 0 && std::abs(fix.timestamp.timeIntervalSinceNow) <= 30 &&
        CLLocationCoordinate2DIsValid(fix.coordinate)) {
        // Retain a coarse scan position, never a precise route.
        found.place = {std::round(fix.coordinate.latitude * 1000) / 1000,
                       std::round(fix.coordinate.longitude * 1000) / 1000,
                       std::max(100, int(std::ceil(fix.horizontalAccuracy)))};
    }
    locating = false;
}

- (void)locationManager:(CLLocationManager *)manager didFailWithError:(NSError *)error {
    locating = false;
}
@end

namespace {
SentinelObserver *observer;
CBCentralManager *central;
CLLocationManager *location;

void finishWifi(NSSet<CWNetwork *> *networks) {
    if (!networks) found.wifiIssue = "Wi-Fi scan failed";
    for (CWNetwork *ap in networks) {
        if (ap.ibss) continue;
        NSString *bssid = ap.bssid.lowercaseString;
        if (!bssid.length || [bssid isEqualToString:@"00:00:00:00:00:00"] ||
            [bssid isEqualToString:@"02:00:00:00:00:00"]) {
            pending.wifi.truncated = true;
            continue;
        }
        add(pending.wifi, found.wifi, {token(bssid), displayName(ap.ssid),
            strength(ap.rssiValue), unsigned(ap.wlanChannel.channelNumber), wifiInfo(ap), std::time(nullptr)});
    }
    if (pending.wifi.truncated && found.wifi.empty()) found.wifiIssue = "Wi-Fi identifiers hidden";
    stage = Stage::Done;
}

void startWifi() {
    stage = Stage::Wifi;
    locating = true;
    location.desiredAccuracy = kCLLocationAccuracyHundredMeters;
    [location requestLocation];
    deadline = millis() + 25000;
    const unsigned scan = attempt;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            CWInterface *interface = CWWiFiClient.sharedWiFiClient.interface;
            const bool enabled = interface.powerOn;
            NSError *error = nil;
            NSSet<CWNetwork *> *networks = enabled ?
                [interface scanForNetworksWithSSID:nil error:&error] : nil;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (stage != Stage::Wifi || scan != attempt) return;
                if (!enabled) {
                    found.wifiIssue = "Wi-Fi off or unavailable";
                    stage = Stage::Done;
                } else {
                    finishWifi(error ? nil : networks);
                }
            });
        }
    });
}

void requestWifi() {
    if (central.isScanning) [central stopScan];
    if (found.bleIssue) {
        pending.ble.clear();
        pending.ble.available = false;
        found.ble.clear();
    }
    stage = Stage::LocationAccess;
    deadline = millis() + 60000;
    if (!location) {
        location = [CLLocationManager new];
        location.delegate = observer;
    }
    if (location.authorizationStatus == kCLAuthorizationStatusNotDetermined)
        [location requestWhenInUseAuthorization];
}

void checkBluetooth() {
    switch (central.state) {
        case CBManagerStatePoweredOn:
            stage = Stage::Listening;
            deadline = millis() + 7000;
            [central scanForPeripheralsWithServices:nil options:nil];
            return;
        case CBManagerStateUnauthorized: found.bleIssue = btDenied; break;
        case CBManagerStatePoweredOff: found.bleIssue = "Bluetooth is off"; break;
        case CBManagerStateUnsupported: found.bleIssue = "Bluetooth unavailable"; break;
        default:
            if (millis() < deadline) return;
            found.bleIssue = "Bluetooth access timed out";
    }
    requestWifi();
}

void checkLocation() {
    const auto status = location.authorizationStatus;
    if (status == kCLAuthorizationStatusAuthorized) {
        startWifi();
    } else if (status != kCLAuthorizationStatusNotDetermined || millis() >= deadline) {
        found.wifiIssue = locationDenied;
        stage = Stage::Done;
    }
}
}  // namespace

namespace mac {
void openMap(bool bluetooth, uint64_t token) {
    @autoreleasepool {
        NSString *link = [NSString stringWithFormat:@"sentinel-maps://device/%c-%llx",
            bluetooth ? 'b' : 'w', (unsigned long long)token];
        NSURL *folder = NSBundle.mainBundle.bundleURL.URLByDeletingLastPathComponent;
        NSURL *app = [folder URLByAppendingPathComponent:@"SentinelMaps.app"].URLByResolvingSymlinksInPath;
        [NSWorkspace.sharedWorkspace openURLs:@[[NSURL URLWithString:link]]
            withApplicationAtURL:app configuration:NSWorkspaceOpenConfiguration.configuration
            completionHandler:^(NSRunningApplication *, NSError *error) {
                if (error) [NSApp presentError:error];
            }];
    }
}

bool openJournal() {
    @autoreleasepool {
        NSURL *base = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
            inDomains:NSUserDomainMask].firstObject;
        if (!base) return false;
        NSURL *folder = [base URLByAppendingPathComponent:@"Sentinel" isDirectory:YES];
        if (![NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES
            attributes:@{NSFilePosixPermissions: @0700} error:nullptr]) return false;
        struct stat st{};
        if (lstat(folder.fileSystemRepresentation, &st) || !S_ISDIR(st.st_mode) ||
            st.st_uid != getuid() || chmod(folder.fileSystemRepresentation, 0700)) return false;
        NSURL *file = [folder URLByAppendingPathComponent:@"sightings.sqlite"];
        return journal.open(file.fileSystemRepresentation) && journal.expire(std::time(nullptr));
    }
}

bool start() {
    @autoreleasepool {
        ++attempt;
        if (!keyed) {
            if (!journal.key(key)) {
                issue = "Cannot open local history";
                return false;
            }
            keyed = true;
        }
        issue = nullptr;
        stage = Stage::BluetoothAccess;
        deadline = millis() + 60000;
        if (!central) {
            observer = [SentinelObserver new];
            central = [[CBCentralManager alloc] initWithDelegate:observer queue:dispatch_get_main_queue()
                options:@{CBCentralManagerOptionShowPowerAlertKey: @NO}];
        }
        return true;
    }
}

Phase poll(watch::Stop &sample, Results &latest) {
    @autoreleasepool {
        if (stage == Stage::BluetoothAccess) checkBluetooth();
        if (stage == Stage::Listening && (millis() >= deadline || found.bleIssue)) requestWifi();
        if (stage == Stage::LocationAccess) checkLocation();
        if (stage == Stage::Wifi && millis() >= deadline) {
            found.wifiIssue = "Wi-Fi scan timed out";
            stage = Stage::Done;
        }
        if (stage == Stage::Listening || stage == Stage::BluetoothAccess) return Phase::Bluetooth;
        if (stage == Stage::Done && locating) {
            stage = Stage::Fix;
            deadline = millis() + 5000;
        }
        if (stage == Stage::Fix && (!locating || millis() >= deadline)) stage = Stage::Done;
        if (stage != Stage::Done) return Phase::Wifi;
        if (locating) [location stopUpdatingLocation];
        locating = false;
        stage = Stage::Idle;
        pending.wifi.available = !found.wifiIssue;
        const bool success = pending.ble.available || pending.wifi.available;
        issue = success ? (found.bleIssue ? found.bleIssue : found.wifiIssue) :
                          "Check Bluetooth and Location access";
        if (success) {
            if (!journal.save(found, std::time(nullptr))) issue = "History not saved. Check disk.";
            sample = pending;
            latest = std::move(found);
        }
        pending.clear();
        found = {};
        return success ? Phase::Ready : Phase::Failed;
    }
}

const char *notice() {
    if (stage == Stage::BluetoothAccess) return "Waiting for Bluetooth access";
    if (stage == Stage::LocationAccess) return "Waiting for Location Services";
    if (stage == Stage::Wifi) return "Scanning Wi-Fi access points";
    if (stage == Stage::Fix) return "Checking scan location";
    return issue;
}

void forget() {
    if (!keyed) return;
    memset_s(key, sizeof key, 0, sizeof key);
    keyed = false;
}

void resetKey() {
    forget();
    issue = nullptr;
}
}  // namespace mac
