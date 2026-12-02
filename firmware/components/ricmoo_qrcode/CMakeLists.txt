# ricmoo/QRCode (commit eafbde4, MIT, see LICENSE.txt), code unchanged. The files are renamed ricmoo_qrcode.* because
# ESP-IDF's qrcode component has its own qrcode.h.
idf_component_register(SRCS "src/ricmoo_qrcode.c" INCLUDE_DIRS "src")
# Written for C99: it typedefs bool, a keyword in C23 (GCC 15's default). Third-party code, its warnings are not ours.
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu17 -w)
