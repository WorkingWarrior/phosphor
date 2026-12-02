# U8g2's C library (BSD-2-Clause, https://github.com/olikraus/u8g2), not kept in this repository: the first configure
# downloads the release archive into .cache/ at the top of the repository, checks its SHA-256, unpacks only csrc/ and
# builds it.
set(U8G2_VERSION "2.36.18")
set(U8G2_SHA256 "467236061a5ff06b883aa8ff0d7045ea8a80b3afb08a335ee54f8d58dca8564c")
get_filename_component(cache "${CMAKE_CURRENT_LIST_DIR}/../../../.cache" ABSOLUTE)
set(u8g2_dir "${cache}/u8g2-${U8G2_VERSION}")

if(NOT EXISTS "${u8g2_dir}/csrc/u8g2.h")
  set(archive "${cache}/u8g2-${U8G2_VERSION}.tar.gz")
  message(STATUS "Downloading U8g2 ${U8G2_VERSION} ...")
  file(DOWNLOAD "https://github.com/olikraus/u8g2/archive/refs/tags/${U8G2_VERSION}.tar.gz" "${archive}"
       EXPECTED_HASH SHA256=${U8G2_SHA256} TLS_VERIFY ON STATUS st)
  list(GET st 0 code)
  if(NOT code EQUAL 0)
    file(REMOVE "${archive}")
    message(FATAL_ERROR "U8g2 download failed: ${st}")
  endif()
  # The archive is mostly docs and tools (84 MB); only the C library is needed.
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${cache}" PATTERNS "u8g2-${U8G2_VERSION}/csrc/*")
  file(REMOVE "${archive}")
endif()

file(GLOB srcs "${u8g2_dir}/csrc/*.c")
idf_component_register(SRCS ${srcs} INCLUDE_DIRS "${u8g2_dir}/csrc")
# Third-party code: its warnings are not ours to fix.
target_compile_options(${COMPONENT_LIB} PRIVATE -w)
