# Online play: libcurl (curl licence) for HTTPS and secure WebSockets. Built here as a static
# library, so the app needs no extra DLLs. TLS comes from the system: Windows' own (Schannel) on
# Windows, OpenSSL on Linux. Android has no TLS library for apps to link: Mbed TLS (Apache 2.0) is
# built in, with the certificates the app carries (P64_CURL_MBEDTLS=ON does the same on Linux, to
# test it). This directory has its own scope, like ../archives.
include(FetchContent)

set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(BUILD_LIBCURL_DOCS OFF CACHE BOOL "" FORCE)
set(BUILD_MISC_DOCS OFF CACHE BOOL "" FORCE)
set(ENABLE_CURL_MANUAL OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
# Only HTTP(S) and WebSockets. (HTTP_ONLY would switch WebSockets off too.)
set(HTTP_ONLY OFF CACHE BOOL "" FORCE)
foreach(proto DICT FILE FTP GOPHER IMAP IPFS LDAP LDAPS MQTT POP3 RTSP SMB SMTP TELNET TFTP)
  set(CURL_DISABLE_${proto} ON CACHE BOOL "" FORCE)
endforeach()
set(CURL_DISABLE_WEBSOCKETS OFF CACHE BOOL "" FORCE)
foreach(opt CURL_USE_LIBPSL CURL_USE_LIBSSH2 CURL_USE_LIBSSH CURL_USE_GSSAPI USE_NGHTTP2 USE_LIBIDN2 CURL_BROTLI
            CURL_ZSTD CURL_ZLIB USE_LIBRTMP CURL_USE_GNUTLS CURL_USE_MBEDTLS CURL_USE_WOLFSSL ENABLE_ARES)
  set(${opt} OFF CACHE BOOL "" FORCE)
endforeach()
option(P64_CURL_MBEDTLS "TLS through Mbed TLS (always on Android)" OFF)
if(ANDROID)
  set(P64_CURL_MBEDTLS ON)
endif()
if(WIN32)
  set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
  set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
elseif(P64_CURL_MBEDTLS)
  set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
  set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
  set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(p64_mbedtls
    GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
    GIT_TAG v3.6.4
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(p64_mbedtls)
  set(CURL_USE_SCHANNEL OFF CACHE BOOL "" FORCE)
  set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
  set(CURL_USE_MBEDTLS ON CACHE BOOL "" FORCE)
  # curl looks Mbed TLS up as an installed library; these point it at the one built here.
  set(MBEDTLS_INCLUDE_DIR "${p64_mbedtls_SOURCE_DIR}/include" CACHE PATH "" FORCE)
  set(MBEDTLS_LIBRARY mbedtls CACHE STRING "" FORCE)
  set(MBEDX509_LIBRARY mbedx509 CACHE STRING "" FORCE)
  set(MBEDCRYPTO_LIBRARY mbedcrypto CACHE STRING "" FORCE)
else()
  set(CURL_USE_SCHANNEL OFF CACHE BOOL "" FORCE)
  set(CURL_USE_OPENSSL ON CACHE BOOL "" FORCE)
endif()

FetchContent_Declare(p64_curl
  GIT_REPOSITORY https://github.com/curl/curl.git
  GIT_TAG curl-8_19_0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(p64_curl)

add_library(p64_curl INTERFACE)
target_link_libraries(p64_curl INTERFACE CURL::libcurl_static)
