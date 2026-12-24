cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(solid_syslog_example_zephyr LANGUAGES C)

target_sources(app PRIVATE src/main.c)

# A posture over TLS builds in the certificate of the example's own authority,
# which certificates/make_certificates.py makes.
if(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS)
  set(authority ${CMAKE_CURRENT_SOURCE_DIR}/../certificates/ca.pem)
  if(NOT EXISTS ${authority})
    message(FATAL_ERROR
      "certificates/ca.pem is not there. Make it with: "
      "python certificates/make_certificates.py")
  endif()

  target_sources(app PRIVATE src/credentials.c)
  generate_inc_file_for_target(
    app ${authority} ${ZEPHYR_BINARY_DIR}/include/generated/ca.pem.inc)
endif()

# A posture that seals the store makes the key it is sealed under.
target_sources_ifdef(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_STORE_POLICY_HMAC_SHA256
  app PRIVATE src/store_key.c)
