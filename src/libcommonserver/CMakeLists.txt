if(APPLE)
    project(libcommonserver LANGUAGES C CXX OBJC OBJCXX)
else()
    project(libcommonserver LANGUAGES C CXX)
endif()

find_package(Qt6 REQUIRED Core)
find_package(SQLite3 3.53.0 REQUIRED)
find_package(Poco 1.15.2 REQUIRED Foundation Net Crypto JSON Util)
find_package(OpenSSL 3.6.2 REQUIRED SSL Crypto)
find_package(xxHash 0.8.2 REQUIRED)
find_package(keychain REQUIRED)

if(UNIX AND CMAKE_BUILD_TYPE MATCHES "RelWithDebInfo")
    # Use fallback library types for imported dependencies
    set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO RelWithDebInfo NoConfig)
endif()

set(CMAKE_AUTOMOC TRUE)

add_definitions(-DUNICODE)
add_definitions(-D_UNICODE)

# Sources
set(libcommonserver_SRCS
    # Utility
    utility/utility.h utility/utility.cpp
    utility/checksumverifier.h utility/checksumverifier.cpp
    utility/crypto.h
    utility/selfsignedcert.h utility/selfsignedcert.cpp
    utility/truststorehelper.h
    utility/certificateblocklist.h utility/certificateblocklist.cpp
    utility/stateholder.h
    utility/jsonparserutility.h
    utility/kdexception.h utility/kdexception.cpp
    # Db
    db/sqlitedb.h db/sqlitedb.cpp
    db/sqlitequery.h db/sqlitequery.cpp
    db/db.h db/db.cpp
    db/dbdefs.h
    # Data
    data/serverparameters.h data/serverparameters.cpp
    # Network
    # VFS
    vfs/vfs.h vfs/vfs.cpp
    vfs/workerinfo.h vfs/vfsworker.h
    vfs/plugin.h vfs/plugin.cpp
    # Io
    io/filestat.h
    io/iohelper.h io/iohelper.cpp
    io/cachedirectory.h io/cachedirectory.cpp
    # Log
    log/log.h log/log.cpp
    log/customrollingfileappender.h log/customrollingfileappender.cpp
    # Keychain manager
    keychainmanager/apitoken.h keychainmanager/apitoken.cpp
    keychainmanager/keychainstorage.h keychainmanager/keychainstorage.cpp
    keychainmanager/keychainmanager.h keychainmanager/keychainmanager.cpp
)

if(APPLE)
    list(APPEND libcommonserver_SRCS io/iohelper_mac.h io/iohelper_mac.mm io/iohelper_mac.cpp)
    set_property(SOURCE io/iohelper_mac.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")

    list(APPEND libcommonserver_SRCS db/tccdatabase_mac.h db/tccdatabase_mac.cpp)

    list(APPEND libcommonserver_SRCS utility/utility_mac.cpp utility/utility_mac.mm)
    set_property(SOURCE utility/utility_mac.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")
    list(APPEND libcommonserver_SRCS utility/truststorehelper_mac.mm)
    set_property(SOURCE utility/truststorehelper_mac.mm APPEND_STRING PROPERTY COMPILE_FLAGS "-fobjc-arc")
elseif(WIN32)
    list(APPEND libcommonserver_SRCS io/iohelper_win.h io/iohelper_win.cpp utility/utility_win.cpp)
    list(APPEND libcommonserver_SRCS utility/digitalsignaturechecker_win.h utility/digitalsignaturechecker_win.cpp)
    list(APPEND libcommonserver_SRCS utility/truststorehelper_win.cpp)
else()
    list(APPEND libcommonserver_SRCS io/iohelper_linux.cpp utility/utility_linux.cpp)
    list(APPEND libcommonserver_SRCS utility/truststorehelper_linux.cpp)
endif()

# Target
add_library(${libcommonserver_NAME} STATIC ${libcommonserver_SRCS})

# Precompiled headers
set(PC_HEADER_FILES
    # std c++
    "$<$<COMPILE_LANGUAGE:CXX>:<deque$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<filesystem$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<fstream$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<iostream$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<memory$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<sstream$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<string$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<sys/stat.h$<ANGLE-R>>"
    # Qt
    "$<$<COMPILE_LANGUAGE:CXX>:<qdir.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qfile.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qlist.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qmutex.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qobject.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qstring.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qthread.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<qwaitcondition.h$<ANGLE-R>>"
    # log4cplus
    "$<$<COMPILE_LANGUAGE:CXX>:<log4cplus/fileappender.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<log4cplus/logger.h$<ANGLE-R>>"
    "$<$<COMPILE_LANGUAGE:CXX>:<log4cplus/loggingmacros.h$<ANGLE-R>>"
    # sqlite
    "$<$<COMPILE_LANGUAGE:CXX>:<sqlite3.h$<ANGLE-R>>"
    # kDrive
    "$<$<COMPILE_LANGUAGE:CXX>:libcommon/utility/types.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:libcommon/utility/utility.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:libcommonserver/io/iohelper.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:libcommonserver/log/log.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:libcommonserver/utility/utility.h>"
)

target_precompile_headers(${libcommonserver_NAME} PRIVATE ${PC_HEADER_FILES})

set_target_properties(${libcommonserver_NAME} PROPERTIES
    VERSION ${KDRIVE_VERSION}
    SOVERSION ${KDRIVE_VERSION_BUILD}
    RUNTIME_OUTPUT_DIRECTORY ${BIN_OUTPUT_DIRECTORY}
)

generate_export_header(${libcommonserver_NAME}
    BASE_NAME ${libcommonserver_NAME}
    EXPORT_MACRO_NAME COMMONSERVER_EXPORT
    EXPORT_FILE_NAME commonserverlib.h
)

# Includes
if(WIN32)
    target_include_directories(${libcommonserver_NAME} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_BINARY_DIR}
        "C:/Program Files (x86)/libzip/include"
    )
else()
    target_include_directories(${libcommonserver_NAME} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_BINARY_DIR}
        ${CMAKE_SOURCE_DIR}/src/3rdparty/utf8proc)
endif()

# Link
target_link_libraries(${libcommonserver_NAME}
    ${libcommon_NAME}
    SQLite::SQLite3
    Poco::Foundation Poco::Net Poco::Crypto Poco::JSON Poco::Util
    OpenSSL::SSL OpenSSL::Crypto
    xxHash::xxhash
    keychain::keychain)

if(WIN32)
    target_link_libraries(${libcommonserver_NAME}
        Secur32
        Wintrust
        Crypt32)
elseif(APPLE)
    # utility_mac.mm
    find_library(FOUNDATION_LIBRARY NAMES Foundation)
    find_library(CORESERVICES_LIBRARY NAMES CoreServices)
    find_library(APPKIT_LIBRARY NAMES AppKit)
    find_library(SECURITY_LIBRARY NAMES Security)
    find_library(SERVICE_MANAGEMENT_LIBRARY NAMES ServiceManagement)
    find_library(UNIFORM_TYPE_IDENTIFIERS_LIBRARY NAMES UniformTypeIdentifiers)

    target_link_libraries(${libcommonserver_NAME}
        ${FOUNDATION_LIBRARY}
        ${CORESERVICES_LIBRARY}
        ${APPKIT_LIBRARY}
        ${SECURITY_LIBRARY}
        ${SERVICE_MANAGEMENT_LIBRARY}
        ${UNIFORM_TYPE_IDENTIFIERS_LIBRARY}
    )
endif()
