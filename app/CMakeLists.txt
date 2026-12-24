cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(solid_syslog_example_zephyr LANGUAGES C)

target_sources(app PRIVATE src/main.c)

# A posture over TLS builds in the certificate of the example's own authority,
# and one whose fragment names a tag for the device's own certificate builds
# that in too, with its private key. certificates/make_certificates.py makes
# them all.
if(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS)
  set(certificates ${CMAKE_CURRENT_SOURCE_DIR}/../certificates)
  set(built_in ca.pem)
  if(NOT CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS_CLIENT_TAG EQUAL -1)
    list(APPEND built_in device.pem device-key.pem)
  endif()

  foreach(file ${built_in})
    if(NOT EXISTS ${certificates}/${file})
      message(FATAL_ERROR
        "certificates/${file} is not there. Make it with: "
        "python certificates/make_certificates.py")
    endif()
    generate_inc_file_for_target(
      app ${certificates}/${file} ${ZEPHYR_BINARY_DIR}/include/generated/${file}.inc)
  endforeach()

  target_sources(app PRIVATE src/credentials.c)
endif()

# A posture that seals the store, under either policy, makes the key it is
# sealed under.
if(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_STORE_POLICY_HMAC_SHA256
    OR CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_STORE_POLICY_AES_GCM)
  target_sources(app PRIVATE src/store_key.c)
endif()
