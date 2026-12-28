# Builds a pinned libjpeg-turbo from source as a static library, for use in
# place of the bundled lib/jpeg-9a (UseTurboJPEG).
#
# Including this sets JPEG_INCLUDE_DIR and JPEG_LIBRARIES the way FindJPEG and
# lib/jpeg-9a do. The library only exists once the external build has run, so
# every target that links it also has to depend on the libjpeg-turbo target.
#
# Based on fau's work on building jk2mv with libjpeg-turbo:
# https://github.com/aufau/jk2mv-cmake-superbuild

include(ExternalProject)

# The archive is checked against its hash, file times don't matter
if(POLICY CMP0135)
	cmake_policy(SET CMP0135 NEW)
endif()

# Forward the toolchain so cross builds (e.g. linux-i686) stay consistent
set(TurboToolchainArgs "")
if(CMAKE_TOOLCHAIN_FILE)
	get_filename_component(TurboToolchainFile "${CMAKE_TOOLCHAIN_FILE}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
	list(APPEND TurboToolchainArgs "-DCMAKE_TOOLCHAIN_FILE=${TurboToolchainFile}")
endif()

# libjpeg-turbo names it jpeg-static.lib only for MSVC-like compilers, and
# multi-config generators put it in a per-config folder
if(MSVC)
	set(TurboJpegName "jpeg-static.lib")
else()
	set(TurboJpegName "${CMAKE_STATIC_LIBRARY_PREFIX}jpeg${CMAKE_STATIC_LIBRARY_SUFFIX}")
endif()
get_property(TurboMultiConfig GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(TurboMultiConfig)
	set(TurboConfigDir "/$<CONFIG>")
else()
	set(TurboConfigDir "")
endif()

# Adds one libjpeg-turbo build for osxArch (empty = the default target)
function(openjk_add_libjpeg_turbo name osxArch)
	if(osxArch)
		set(arch "${osxArch}")
	else()
		set(arch "${Architecture}")
	endif()

	set(simdArgs "")
	if((NOT osxArch AND X86) OR arch MATCHES "x86_64|i386")
		find_program(NasmExecutable NAMES nasm)
		if(NasmExecutable)
			list(APPEND simdArgs -DWITH_SIMD=1 "-DCMAKE_ASM_NASM_COMPILER=${NasmExecutable}")
		else()
			message(WARNING "NASM assembler not found - libjpeg-turbo will be built without SIMD optimizations")
			list(APPEND simdArgs -DWITH_SIMD=0)
		endif()
	elseif(arch MATCHES "^arm")
		list(APPEND simdArgs -DWITH_SIMD=1)
	else()
		list(APPEND simdArgs -DWITH_SIMD=0)
	endif()

	ExternalProject_Add(${name}
		URL "https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.1.4.1/libjpeg-turbo-3.1.4.1.tar.gz"
		URL_HASH SHA256=ecae8008e2cc9ade2f2c1bb9d5e6d4fb73e7c433866a056bd82980741571a022
		BUILD_COMMAND ${CMAKE_COMMAND} --build . --target jpeg-static --config $<CONFIG>
		INSTALL_COMMAND ""
		BUILD_BYPRODUCTS "<BINARY_DIR>${TurboConfigDir}/${TurboJpegName}"
		CMAKE_ARGS
			${simdArgs}
			${TurboToolchainArgs}
			-DENABLE_SHARED=0
			-DCMAKE_POSITION_INDEPENDENT_CODE=ON
			-DWITH_CRT_DLL=1
			-DWITH_ARITH_ENC=0
			-DWITH_TURBOJPEG=0
			-DWITH_TOOLS=0
			-DWITH_TESTS=0
			"-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
			"-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
			"-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
			"-DCMAKE_OSX_SYSROOT=${CMAKE_OSX_SYSROOT}"
			"-DCMAKE_OSX_ARCHITECTURES=${osxArch}")

	ExternalProject_Get_Property(${name} BINARY_DIR SOURCE_DIR)
	# jconfig.h is generated, so it is in the build folder
	set(${name}_INCLUDE_DIR "${SOURCE_DIR}/src" "${BINARY_DIR}" PARENT_SCOPE)
	set(${name}_LIBRARY "${BINARY_DIR}${TurboConfigDir}/${TurboJpegName}" PARENT_SCOPE)
endfunction()

list(LENGTH CMAKE_OSX_ARCHITECTURES TurboArchCount)
if(TurboArchCount GREATER 1)
	# libjpeg-turbo refuses multiple architectures, so build each one and lipo them
	set(TurboSliceTargets "")
	set(TurboSliceLibs "")
	foreach(TurboArch ${CMAKE_OSX_ARCHITECTURES})
		openjk_add_libjpeg_turbo(libjpeg-turbo-${TurboArch} ${TurboArch})
		list(APPEND TurboSliceTargets libjpeg-turbo-${TurboArch})
		list(APPEND TurboSliceLibs "${libjpeg-turbo-${TurboArch}_LIBRARY}")
		# (the headers don't depend on the architecture)
		set(JPEG_INCLUDE_DIR "${libjpeg-turbo-${TurboArch}_INCLUDE_DIR}")
	endforeach()

	set(JPEG_LIBRARIES "${CMAKE_BINARY_DIR}/libjpeg-turbo-universal${TurboConfigDir}/${TurboJpegName}")
	add_custom_command(OUTPUT "${JPEG_LIBRARIES}"
		COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/libjpeg-turbo-universal${TurboConfigDir}"
		COMMAND lipo -create -output "${JPEG_LIBRARIES}" ${TurboSliceLibs}
		DEPENDS ${TurboSliceTargets} ${TurboSliceLibs})
	add_custom_target(libjpeg-turbo DEPENDS "${JPEG_LIBRARIES}")
else()
	openjk_add_libjpeg_turbo(libjpeg-turbo "${CMAKE_OSX_ARCHITECTURES}")
	set(JPEG_INCLUDE_DIR "${libjpeg-turbo_INCLUDE_DIR}")
	set(JPEG_LIBRARIES "${libjpeg-turbo_LIBRARY}")
endif()
