# File Provider can add FinderInfo as soon as an app appears in Documents.
# Sign a clean local copy, then return its binary and seal to the build folder.
execute_process(COMMAND mktemp -d OUTPUT_VARIABLE tmp OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ditto --noextattr --norsrc "${APP}" "${tmp}/Sentinel.app"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND codesign --force --sign - "${tmp}/Sentinel.app"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND codesign --verify --strict "${tmp}/Sentinel.app"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ditto "${tmp}/Sentinel.app/Contents" "${APP}/Contents"
    COMMAND_ERROR_IS_FATAL ANY)
file(REMOVE_RECURSE "${tmp}")
execute_process(COMMAND codesign --verify "${APP}" COMMAND_ERROR_IS_FATAL ANY)
