cmake_minimum_required(VERSION 3.19)
project(mysql VERSION 0.7.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(ExternalProject)
include(FetchContent)

FetchContent_Declare(omp-sdk
	GIT_REPOSITORY https://github.com/openmultiplayer/open.mp-sdk.git
	GIT_TAG 08cc69a32d96c0eb8fe063d26c78259e54ca853f
)
FetchContent_Declare(pawn
	GIT_REPOSITORY https://github.com/openmultiplayer/compiler.git
	GIT_TAG 29f1a8c7fd2e01929807cd8c50353fbc93bbd651
	SOURCE_SUBDIR none
)
FetchContent_Declare(mariadbcc
	GIT_REPOSITORY https://github.com/mariadb-corporation/mariadb-connector-c.git
	GIT_TAG v3.4.11
	GIT_SHALLOW TRUE
	SOURCE_SUBDIR none
)
FetchContent_MakeAvailable(omp-sdk pawn mariadbcc)

set(MARIADB_BUILD "${CMAKE_BINARY_DIR}/mariadb")
set(MARIADB_ARGS
	-DWITH_UNIT_TESTS=OFF
	-DWITH_CURL=OFF
	-DWITH_EXTERNAL_ZLIB=OFF
	-DCLIENT_PLUGIN_DIALOG=STATIC
	-DCLIENT_PLUGIN_CLIENT_ED25519=STATIC
	-DCLIENT_PLUGIN_CACHING_SHA2_PASSWORD=STATIC
	-DCLIENT_PLUGIN_SHA256_PASSWORD=STATIC
	-DCLIENT_PLUGIN_MYSQL_CLEAR_PASSWORD=STATIC
	-DCLIENT_PLUGIN_AUTH_GSSAPI_CLIENT=OFF
	-DCLIENT_PLUGIN_MYSQL_OLD_PASSWORD=OFF
	-DCLIENT_PLUGIN_REMOTE_IO=OFF
)

if(WIN32)
	set(MARIADB_LIBRARY "${MARIADB_BUILD}/libmariadb/Release/mariadbclient.lib")
	file(TO_NATIVE_PATH "${mariadbcc_SOURCE_DIR}/" MARIADB_SOURCE_PREFIX)
	list(APPEND MARIADB_ARGS
		"-DCMAKE_C_FLAGS=/DWIN32 /D_WINDOWS /d1trimfile:${MARIADB_SOURCE_PREFIX}"
		-DWITH_SSL=SCHANNEL
		-DCLIENT_PLUGIN_PVIO_NPIPE=STATIC
		-DCLIENT_PLUGIN_PVIO_SHMEM=STATIC
	)
else()
	set(OPENSSL_USE_STATIC_LIBS TRUE)
	find_package(OpenSSL 3 REQUIRED)
	find_package(Threads REQUIRED)
	set(MARIADB_LIBRARY "${MARIADB_BUILD}/libmariadb/libmariadbclient.a")
	list(APPEND MARIADB_ARGS
		"-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
		"-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS} -ffile-prefix-map=${mariadbcc_SOURCE_DIR}/="
		-DCMAKE_BUILD_TYPE=Release
		-DCMAKE_POSITION_INDEPENDENT_CODE=ON
		-DWITH_SSL=OPENSSL
		"-DOPENSSL_ROOT_DIR=${OPENSSL_ROOT_DIR}"
		-DOPENSSL_USE_STATIC_LIBS=TRUE
	)
endif()

ExternalProject_Add(mariadb
	SOURCE_DIR "${mariadbcc_SOURCE_DIR}"
	BINARY_DIR "${MARIADB_BUILD}"
	CMAKE_ARGS ${MARIADB_ARGS}
	BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release --target mariadbclient
	INSTALL_COMMAND ""
	BUILD_BYPRODUCTS "${MARIADB_LIBRARY}"
)

add_library(argon2-sse2 OBJECT external/argon2/src/opt.c)
add_library(argon2-avx2 OBJECT external/argon2/src/opt.c)
target_compile_definitions(argon2-sse2 PRIVATE fill_segment=fill_segment_sse2)
target_compile_definitions(argon2-avx2 PRIVATE fill_segment=fill_segment_avx2)
foreach(variant argon2-sse2 argon2-avx2)
	target_include_directories(${variant} PRIVATE external/argon2/include external/argon2/src)
endforeach()
if(MSVC)
	target_compile_options(argon2-avx2 PRIVATE /arch:AVX2)
else()
	target_compile_options(argon2-sse2 PRIVATE -msse2)
	target_compile_options(argon2-avx2 PRIVATE -mavx2)
endif()

add_library(passwords STATIC
	external/argon2/src/argon2.c
	external/argon2/src/core.c
	external/argon2/src/encoding.c
	external/argon2/src/thread.c
	external/argon2/src/blake2/blake2b.c
	external/crypt_blowfish/crypt_blowfish.c
	src/argon2-dispatch.c
	$<TARGET_OBJECTS:argon2-sse2>
	$<TARGET_OBJECTS:argon2-avx2>
)
target_include_directories(passwords
	PUBLIC external/argon2/include external/crypt_blowfish
	PRIVATE external/argon2/src
)
target_compile_definitions(passwords PRIVATE BF_NO_ASM)
if(NOT MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "(x86)|(X86)|(amd64)|(AMD64)")
	target_compile_options(passwords PRIVATE -msse2)
endif()

add_library(mysql SHARED
	src/amx.cpp
	src/connection.cpp
	src/format.cpp
	src/main.cpp
	src/natives.cpp
	src/passwords.cpp
	src/results.cpp
	src/socket.cpp
	external/yyjson/yyjson.c
)
if(WIN32)
	target_sources(mysql PRIVATE src/plugin.def)
endif()
set_target_properties(mysql PROPERTIES PREFIX "")
add_dependencies(mysql mariadb)
target_include_directories(mysql PRIVATE
	"${pawn_SOURCE_DIR}/source"
	"${pawn_SOURCE_DIR}/source/linux"
	"${mariadbcc_SOURCE_DIR}/include"
	"${MARIADB_BUILD}/include"
	external/yyjson
)
target_compile_definitions(mysql PRIVATE
	HAVE_STDINT_H=1
	PAWN_CELL_SIZE=32
	COMPONENT_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
	COMPONENT_VERSION_MINOR=${PROJECT_VERSION_MINOR}
	COMPONENT_VERSION_PATCH=${PROJECT_VERSION_PATCH}
	COMPONENT_VERSION="${PROJECT_VERSION}"
)
if(WIN32)
	target_compile_definitions(mysql PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
	target_link_libraries(mysql PRIVATE OMP-SDK passwords "${MARIADB_LIBRARY}" ws2_32 advapi32 shlwapi crypt32 bcrypt secur32)
else()
	target_compile_options(mysql PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
	target_link_options(mysql PRIVATE -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL)
	target_link_libraries(mysql PRIVATE OMP-SDK passwords "${MARIADB_LIBRARY}" OpenSSL::SSL OpenSSL::Crypto Threads::Threads ${CMAKE_DL_LIBS})
endif()
if(MSVC)
	target_compile_options(mysql PRIVATE /W3 /utf-8)
endif()
