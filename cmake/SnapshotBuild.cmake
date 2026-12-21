# Refresh only the capture translation unit when HEAD changes. Source
# archives and cross builds without Git still report the release version.
set(revision "unknown")
if(EXISTS ".git")
  execute_process(COMMAND git rev-parse --verify HEAD
                  RESULT_VARIABLE status OUTPUT_VARIABLE head
                  OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(status EQUAL 0 AND head MATCHES "^[0-9a-f]+$")
    set(revision "${head}")
  endif()
endif()
file(CONFIGURE OUTPUT "${HEADER}" CONTENT
"#define MOPPE_SHOT_VERSION \"@VERSION@\"
#define MOPPE_SHOT_REVISION \"@revision@\"
" @ONLY)
