cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(example_device LANGUAGES C)

target_sources(app PRIVATE
  src/main.c
  src/boot_count.c
  src/collector.c
  src/credentials.c
  src/crypto_locks.c
  src/device_settings.c
  src/form.c
  src/location.c
  src/login.c
  src/page.c
  src/reset_cause.c
  src/session.c
  src/store_key.c
  src/wall_clock.c
  src/web_server.c
)

# Mbed TLS is built with the configuration and the lock types in mbedtls/,
# which app/prj.conf names, so its build has to find them.
zephyr_include_directories(mbedtls)

# Zephyr's HTTP server finds a service's resources in a linker section named
# after the service. sections-rom.ld places it for Zephyr's linker script, and
# the lines after it do the same for a build that has CMake write the script.
zephyr_linker_sources(SECTIONS sections-rom.ld)
zephyr_linker_section(NAME http_resource_desc_example_service
  KVMA RAM_REGION GROUP RODATA_REGION)

# The device's certificate and private key, and the certificate of the
# authority that issued the collector's, are built into the application.
# certificates/make_certificates.py makes them.
set(certificates ${CMAKE_CURRENT_SOURCE_DIR}/../certificates)
foreach(file device.pem device-key.pem ca.pem)
  if(NOT EXISTS ${certificates}/${file})
    message(FATAL_ERROR
      "certificates/${file} is not there. Make it with: "
      "python certificates/make_certificates.py")
  endif()
  generate_inc_file_for_target(
    app ${certificates}/${file} ${ZEPHYR_BINARY_DIR}/include/generated/${file}.inc)
endforeach()
