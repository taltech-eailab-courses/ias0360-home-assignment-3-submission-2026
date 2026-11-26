set(_wifi_env_file "${CMAKE_CURRENT_LIST_DIR}/../.env")

if(EXISTS "${_wifi_env_file}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_wifi_env_file}")
    foreach(_wifi_setting OCR_WIFI_SSID OCR_WIFI_PASSWORD)
        if("${${_wifi_setting}}" STREQUAL "")
            execute_process(
                COMMAND /bin/sh -c [=[
                    unset OCR_WIFI_SSID OCR_WIFI_PASSWORD
                    . "$1" || exit 1
                    case "$2" in
                        OCR_WIFI_SSID)
                            test "${OCR_WIFI_SSID+x}" = x || exit 1
                            printf '%s' "$OCR_WIFI_SSID"
                            ;;
                        OCR_WIFI_PASSWORD)
                            test "${OCR_WIFI_PASSWORD+x}" = x || exit 1
                            printf '%s' "$OCR_WIFI_PASSWORD"
                            ;;
                    esac
                ]=] wifi-env "${_wifi_env_file}" "${_wifi_setting}"
                RESULT_VARIABLE _wifi_result
                OUTPUT_VARIABLE _wifi_value
                ERROR_QUIET
            )
            if(NOT _wifi_result STREQUAL "0")
                message(FATAL_ERROR "Could not read ${_wifi_setting} from .env")
            endif()
            set(${_wifi_setting} "${_wifi_value}")
        endif()
    endforeach()
endif()
