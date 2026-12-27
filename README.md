# solid-syslog-example-zephyr

An example of adding
[SolidSyslog](https://github.com/cososo-ltd/solid-syslog) to a Zephyr
application. The application is a networked device that serves one page over
HTTPS and takes a login. With SolidSyslog added, it sends a record of each
start, login, sign-out and change of a setting to a syslog collector over
mutual TLS, and keeps each record on flash, encrypted, until the collector
has it. Where the collector is, is set on the device's page.

It runs under QEMU as `mps2/an385`, and on ST's NUCLEO-F767ZI.

## What the application does

The page says which device it is, its version, the time, how long it has
been up and how many times it has started, and offers a login. A login that is accepted is
answered with a session cookie, and the page then says the browser is signed
in and offers a button to sign out. A session lasts fifteen minutes unless it
is signed out of first. On a device that knows the time it outlasts a
restart, and on one that does not it ends with the restart.

A browser that is signed in is also shown the device's settings, which are
what whoever installs the device sets on its page, where the rest is set in
the build. They are the location, a line of text the page shows, and the
collector's host and port. A setting that is changed outlasts a restart, and
a button restores every setting to the value the build gave it. A setting
sent with no session is refused, and so is one the device cannot take, and
neither changes anything.

Each thing it does uses a part of Zephyr:

| The application | Zephyr |
| --- | --- |
| serves a page | the HTTP server, over sockets, TCP and IPv4 |
| over HTTPS | TLS sockets on Mbed TLS, with the device's certificate and key as TLS credentials |
| shows the time | SNTP, asked again until it answers, and the DNS resolver for the server's name |
| names itself | the network hostname |
| counts its starts, and keeps its settings | settings, on a flash partition |
| signs a session | PSA Crypto, with a key that secure storage keeps across a restart |
| checks a login | a thread in user mode |
| says why it restarted | the hardware information driver |

`app/prj.conf` turns each of these on and says why, and sizes the stacks and
the network's buffers from what was measured.

## How SolidSyslog was added

This branch is the application's history in five commits, and each one builds
and runs. The first is the application without SolidSyslog, and the README at
each commit describes the application as it is there:

| Commit | The application |
| --- | --- |
| Baseline | serves its page and takes a login, with no SolidSyslog in it |
| Stage 1 | sends a record of each event over mutual TLS, and shows SolidSyslog's reports on its console |
| Stage 2 | keeps each record on flash, encrypted, until the collector has it |
| Stage 3 | is told where its collector is on its page |
| Stage 4 | says in every record where it is installed, and in a login's who tried |

What they add is small, because SolidSyslog's Zephyr pack makes the logger
from Kconfig, and the application holds no code that sets one up.

1. **The manifest names it.** SolidSyslog is a Zephyr module, so a project in
   `west.yml` is all the build needs to find it:

   ```yaml
   - name: solid-syslog
     remote: cososo-ltd
     revision: 9d2b23c822ebb730afe03c53f6634b2374c5aee9
     path: modules/lib/solid-syslog
   ```

2. **`app/prj.conf` turns the logger on**, and says how it sends:

   ```text
   CONFIG_SOLIDSYSLOG=y
   CONFIG_SOLIDSYSLOG_LOGGER=y
   CONFIG_SOLIDSYSLOG_LOGGER_APP_NAME="example-device"
   CONFIG_SOLIDSYSLOG_LOGGER_UDP=n
   CONFIG_SOLIDSYSLOG_LOGGER_TLS=y
   CONFIG_SOLIDSYSLOG_LOGGER_TLS_TRUST_TAG=1
   CONFIG_SOLIDSYSLOG_LOGGER_TLS_CLIENT_TAG=2
   CONFIG_SOLIDSYSLOG_LOGGER_TLS_PEER_NAME="collector.example"
   ```

   The two tags are Zephyr's TLS credentials. The device's certificate and
   key were already registered for its page, and naming them as the logger's
   client tag is what makes the connection mutual TLS. `credentials.c`
   registers one more: the certificate of the authority that issued the
   collector's.

3. **The application answers where the collector is.** The logger keeps no
   copy of the application's settings. It asks, by calling two functions the
   application defines, and `collector.c` answers from the device's settings,
   which gained two rows: the collector's host and its port. The logger takes
   records from the first call and holds them while the host it is given is
   empty, which is until `main()` has registered the credentials, and for as
   long as the setting is left empty:

   ```c
   void SolidSyslogZephyrLogger_GetCollector(struct SolidSyslogZephyrLoggerCollector* collector)
   {
       struct device_setting_view settings[DEVICE_SETTING_COUNT];

       if (atomic_get(&collector_is_named) != 0)
       {
           device_settings_read_all(settings);
           snprintk(collector->Host, sizeof(collector->Host), "%s", settings[DEVICE_SETTING_COLLECTOR_HOST].value);
           collector->Port = (uint16_t)strtoul(settings[DEVICE_SETTING_COLLECTOR_PORT].value, NULL, 10);
       }
   }

   uint32_t SolidSyslogZephyrLogger_GetCollectorVersion(void)
   {
       return (atomic_get(&collector_is_named) != 0) ? ((uint32_t)atomic_get(&moves) + 1U) : 0U;
   }
   ```

   The logger asks for the second before each record it sends, and for the
   first only when that number has moved, which a change to either setting
   makes it do. The records that were waiting go to the collector the
   settings name when they are sent: a device whose collector has gone is
   given another, and delivers what it kept.

4. **Code in kernel mode logs to the logger.** `main()` logs the start, and
   the server's thread logs a sign-out. The call makes the record and returns,
   and the logger's own thread sends it:

   ```c
   const struct SolidSyslogMessage message = {
       .Facility = SOLIDSYSLOG_FACILITY_AUTH,
       .Severity = SOLIDSYSLOG_SEVERITY_INFORMATIONAL,
       .MessageId = "LOGOUT",
       .Msg = text,
   };

   SolidSyslog_Log(SolidSyslogZephyrLogger_Get(), &message);
   ```

5. **Code in user mode logs through the logger's channel.** The login's
   thread cannot reach the logger, which is the point of running it in user
   mode. It logs each attempt with the same message and another call, and
   gives the record structured data of its own, which says who tried and
   from where:

   ```c
   struct attempt_data attempt = {.data = {write_attempt}, .user = user, .peer = peer};
   struct SolidSyslogStructuredData* own[] = {&attempt.data};

   SolidSyslogChannel_LogWithSd(SolidSyslogZephyrLogger_GetChannel(), &message, own, ARRAY_SIZE(own));
   ```

   The channel calls `write_attempt` during that call, on the login's thread,
   and the record carries `[login@32473 user="admin" from="10.0.2.2:60871"]`.
   Code in kernel mode gives a record data of its own the same way, with
   `SolidSyslog_LogWithSd`.

   Two things make that work. The channel lives in a memory partition of its
   own, which `login_start()` adds to the memory domain the thread is in. And
   the record is made on the thread's privileged stack, so `app/prj.conf`
   raises `CONFIG_PRIVILEGED_STACK_SIZE` from Zephyr's default.

6. **The logger keeps its records in a store.** `app/prj.conf` puts the
   store directly on a flash partition, with no filesystem, and has each
   record encrypted there:

   ```text
   CONFIG_SOLIDSYSLOG_LOGGER_STORE_FLASH=y
   CONFIG_PSA_WANT_ALG_GCM=y
   CONFIG_PSA_WANT_KEY_TYPE_AES=y
   CONFIG_SOLIDSYSLOG_LOGGER_STORE_POLICY_AES_GCM=y
   CONFIG_SOLIDSYSLOG_LOGGER_STORE_KEY_ID=0x30000001
   ```

   Each board's overlay says which partition, and the store takes all of it:

   ```dts
   chosen {
       solidsyslog,store-partition = &store_partition;
   };
   ```

   The key is one the device makes at its first start, which PSA Crypto
   keeps under that id. `store_key.c` makes it, and answers the logger when
   it asks whether its store can be used:

   ```c
   bool SolidSyslogZephyrLogger_IsStoreReady(void)
   {
       return atomic_get(&store_key_is_there) != 0;
   }
   ```

   Until the answer is yes the logger sends nothing: a store that encrypts its
   records does not pass them on without their key. A device that cannot
   make its key says so on its console, and its records stay in the logger's
   buffer in RAM, which is sized for eight of the longest and keeps the
   newest.

7. **Every record says where the device is installed.** The Location
   setting is the application's, and `app/prj.conf` says the application
   adds one element of its own to every record:

   ```text
   CONFIG_SOLIDSYSLOG_LOGGER_STRUCTURED_DATA_COUNT=1
   ```

   The logger asks for the element as it is created, by calling a function
   the application defines, and `location.c` answers with an object that
   holds one function:

   ```c
   static struct SolidSyslogStructuredData location = {write_location};

   struct SolidSyslogStructuredData* SolidSyslogZephyrLogger_GetStructuredData(size_t index)
   {
       ARG_UNUSED(index);
       return &location;
   }
   ```

   The logger calls `write_location` as it makes each record, so the element
   says what the setting is then: `[location@32473 site="Plant room 2"]`.
   The records the logger makes of its own accord carry it too. 32473 is the
   enterprise number IANA keeps for examples, and a product uses its
   maker's.

Two kinds of people decide where the records go, and the example keeps
them apart. The engineer decides in the build what must not change in the
field: that the device sends over mutual TLS and nothing else, which
authority it trusts, which certificate it presents, and the name the
collector's certificate must be for. Whoever installs the device decides on
its page where the collector is. The build still gives the collector a first
value, in each board's file under `app/boards/`, which is what restoring the
settings returns to. A product that lets its installer choose the transport
builds the others in, and answers with the transport as it answers with the
host.

A change to any setting is a record, made in the one function that changes
one, and it says who changed what, from what and to what. It is logged once
the change is in place, so the record of a collector that moved goes to the
collector it moved to.

Every record carries the three structured data elements RFC 5424 defines.
The logger adds `meta` itself. `origin` and `timeQuality` are two more
switches in `app/prj.conf`, and for the second the logger asks the
application whether its clock is synchronised, which `wall_clock.c` answers.

The version in `origin` is the application's own. `app/VERSION` states it
once, where Zephyr expects an application's version. The page shows it from
`<zephyr/app_version.h>`, and the logger sends the same one as `swVersion`.
Nothing in `app/prj.conf` repeats it.

The application already had the rest of what the logger needs from Zephyr:
sockets, TLS, a hostname, the time of day, the flash map, and PSA Crypto with
secure storage for its keys. It gained one TLS context for the logger's
connection, and key slots in PSA Crypto for it: a TLS session holds five, and
the default count has room for the three clients' sessions and not for a
fourth.

One addition is not SolidSyslog's own. The application now has two threads
that make TLS connections, the HTTP server's and the logger's, and Zephyr
builds Mbed TLS and PSA Crypto with no locking. Left so, one thread
interrupting the other inside the library corrupts its heap, and the device
stops. `app/mbedtls/` turns the library's own locking on, and
`app/src/crypto_locks.c` gives it Zephyr's mutex to lock with. An
application whose TLS was all on one thread needs the same when a logger
that sends over TLS joins it.

What SolidSyslog cannot do it reports to an error handler, and the logger
installs one that writes each report to Zephyr's log. `app/prj.conf` turns
the log on, so a collector that does not answer shows on the console:

```text
[00:00:05.590,000] <wrn> solidsyslog: ZephyrStream: STREAM_CONNECT_FAILED (769) CONNECT_REFUSED (6), native 116
[00:00:05.590,000] <wrn> solidsyslog: StreamSender: SENDER_DELIVERY_FAILED (257) DELIVERY_FAILED (6)
```

A record waits in the store until the collector has it. One made while the
collector is away is sent when it is back, with records of the logger's own
that say delivery failed and was restored, and it is sent then even if the
device has restarted in between.

SolidSyslog's
[setup page for Zephyr](https://github.com/cososo-ltd/solid-syslog/blob/main/docs/platforms/zephyr/setup.md)
has every option the logger takes.

## Set up

The application builds in a west workspace of its own, which its manifest
describes. Zephyr's
[Getting Started Guide](https://docs.zephyrproject.org/latest/develop/getting_started/index.html)
covers the tools the steps below take for granted: Python, CMake, the
devicetree compiler and the Zephyr SDK with its `arm-zephyr-eabi` toolchain.

```sh
mkdir zephyr-example
cd zephyr-example
python -m venv .venv
. .venv/bin/activate                # Windows: .venv\Scripts\Activate.ps1
pip install west
west init -m https://github.com/cososo-ltd/solid-syslog-example-zephyr --mr release/0.6.0
west update
west packages pip --install
```

The device's certificate and private key are built into the application, and
the repository does not hold them. Make them once:

```sh
cd solid-syslog-example-zephyr
python certificates/make_certificates.py
```

They last 30 days. `--force` replaces them, and the application has to be
built again to take the new ones. One certificate serves both boards: it is
for the name each board's file in `app/boards/` gives the device.

## Run it under QEMU

Start the collector first, in a terminal of its own. It prints each record
it receives, and on its TLS port it takes them only from a device whose
certificate the example's authority issued:

```sh
python collector/collector.py --tls-certificate certificates/collector.pem \
  --tls-key certificates/collector-key.pem --client-ca certificates/ca.pem
```

Then build the application and run it:

```sh
west build -p auto -b mps2/an385 app
west build -t run
```

The console shows the device start:

```text
*** Booting Zephyr OS build v4.5.1 ***
WARNING: Using an insecure PSA ITS encryption key provider.
started on mps2/an385: start 1, reset cause: not known
made the store's key
made the session key
https server started on port 443
[00:00:02.420,000] <wrn> secure_storage: Using an insecure PSA ITS encryption key provider.
[00:00:02.430,000] <inf> fs_zms: 16 Sectors of 4096 bytes
[00:00:02.430,000] <inf> fs_zms: alloc wra: 0, fc0
[00:00:02.430,000] <inf> fs_zms: data wra: 0, 0
```

The lines with a time before them are Zephyr's log, which is where
SolidSyslog's own reports go.

QEMU passes port 8443 of the PC to the device, so the page is at
<https://localhost:8443/>. A browser warns that it does not know who issued
the certificate, unless it is given `certificates/ca.pem` to trust. The user
is `admin` and the password is `example-only`.

From another terminal, this fetches the page, tries the login, changes the
location and restores it, and signs out, checking the certificate as it goes:

```sh
python scripts/check_page.py
```

Each login, each change of a setting and each sign-out shows on the console,
with where it came from:

```text
login refused: user admin from 10.0.2.2:60870
login accepted: user admin from 10.0.2.2:60871
setting changed by admin from 10.0.2.2:60877: location "not set" to "Plant room 2 <west> & 'up'"
setting changed by admin from 10.0.2.2:60886: location "Plant room 2 <west> & 'up'" to "not set"
logout from 10.0.2.2:60904
login accepted: user admin from 10.0.2.2:60906
```

The collector prints the record of each, and of the start before them:

```text
mtls: <29>1 2026-12-26T21:40:09.015685Z zephyr-qemu example-device - START [meta sequenceId="1" sysUpTime="251"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="not set"] started on mps2/an385: start 1, reset cause: not known
mtls: <36>1 2026-12-26T21:40:10.345685Z zephyr-qemu example-device - LOGIN_REFUSED [meta sequenceId="2" sysUpTime="383"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="not set"][login@32473 user="admin" from="10.0.2.2:60870"] login refused: user admin from 10.0.2.2:60870
mtls: <38>1 2026-12-26T21:40:10.465685Z zephyr-qemu example-device - LOGIN_ACCEPTED [meta sequenceId="3" sysUpTime="395"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="not set"][login@32473 user="admin" from="10.0.2.2:60871"] login accepted: user admin from 10.0.2.2:60871
mtls: <109>1 2026-12-26T21:40:11.025685Z zephyr-qemu example-device - SETTING_CHANGED [meta sequenceId="4" sysUpTime="451"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="Plant room 2 <west> & 'up'"] setting changed by admin from 10.0.2.2:60877: location "not set" to "Plant room 2 <west> & 'up'"
mtls: <109>1 2026-12-26T21:40:12.035685Z zephyr-qemu example-device - SETTING_CHANGED [meta sequenceId="5" sysUpTime="552"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="not set"] setting changed by admin from 10.0.2.2:60886: location "Plant room 2 <west> & 'up'" to "not set"
mtls: <38>1 2026-12-26T21:40:14.125685Z zephyr-qemu example-device - LOGOUT [meta sequenceId="6" sysUpTime="761"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="not set"] logout from 10.0.2.2:60904
mtls: <38>1 2026-12-26T21:40:14.425685Z zephyr-qemu example-device - LOGIN_ACCEPTED [meta sequenceId="7" sysUpTime="791"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="not set"][login@32473 user="admin" from="10.0.2.2:60906"] login accepted: user admin from 10.0.2.2:60906
```

Under QEMU the device reaches the PC as `10.0.2.2`, which is where
`app/boards/mps2_an385.conf` says its collector is until the setting is
changed.

To see the device follow its collector, start a second one on other ports:

```sh
python collector/collector.py --port 5515 --tls-port 6515 \
  --tls-certificate certificates/collector.pem \
  --tls-key certificates/collector-key.pem --client-ca certificates/ca.pem
```

Sign in on the page, set the collector port to 6515 and save. The second
collector prints the record of the change, and the device's records from then
on:

```text
mtls: <109>1 2026-12-26T15:33:56.717064Z zephyr-qemu example-device - SETTING_CHANGED [meta sequenceId="4" sysUpTime="620"][timeQuality tzKnown="1" isSynced="1"][origin software="example-device" swVersion="1.0.0"][location@32473 site="not set"] setting changed by admin from 10.0.2.2:56513: collector-port "6514" to "6515"
```

The button that restores the settings sends them to the first collector
again.

Ctrl+A then X stops QEMU.

To see the store at work, stop the collector, run `check_page.py` again,
give the records a few seconds to reach the flash, and stop QEMU. Then start
the collector and `west build -t run`: the collector prints the records of
the logins it missed, ahead of the new start's. The flash they waited on is
the file `example-flash.img` in the build directory, and it does not show
their text.

The application reaches its network through QEMU's user-mode network. On
Linux the QEMU that comes with the Zephyr SDK has one. On Windows and macOS it
does not: install QEMU itself and set `QEMU_BIN_PATH` to the directory that
holds `qemu-system-arm` before the first build.

## Run it on the NUCLEO-F767ZI

The store is on a Winbond W25Q128 flash in a breakout, Adafruit's 5643, wired
to the board's CN8 and CN9 connectors:

| Signal | Pin | Connector | Breakout pad |
| --- | --- | --- | --- |
| 3V3 | - | CN8 pin 7 | `VIN` |
| GND | - | CN9 pin 12 | `GND` |
| SCK | PE2 | CN9 pin 14 | `SCK` |
| MISO | PE5 | CN9 pin 18 | `MISO` |
| MOSI | PE6 | CN9 pin 20 | `MOSI` |
| chip select | PE3 | CN9 pin 22 | `CS` |

The board's own flash is the processor's, and it does not suit a store: an
erase of one of its 256 KB sectors took 1.96 s, measured, and the processor
runs nothing while it lasts, so the device stops and its clock falls behind.
An erase of one of the W25Q128's 4 KB sectors took 100 ms, and the device
carries on through it.

A board without the breakout still runs. The logger sends one record of its
own, `NOR_FLASH_IO_FAILED`, and sends the application's records with no store
to keep them in.

`app/boards/nucleo_f767zi.conf` holds placeholder addresses. Give the board's
own when building, with the PC's as its collector:

```sh
west build -p auto -b nucleo_f767zi app -- \
  -DCONFIG_NET_CONFIG_MY_IPV4_ADDR=\"192.0.2.10\" \
  -DCONFIG_NET_CONFIG_MY_IPV4_NETMASK=\"255.255.255.0\" \
  -DCONFIG_NET_CONFIG_MY_IPV4_GW=\"192.0.2.1\" \
  -DCONFIG_NET_CONFIG_SNTP_INIT_SERVER=\"192.0.2.1\" \
  -DCONFIG_EXAMPLE_COLLECTOR_HOST=\"192.0.2.1\"
west flash
```

`west flash` uses STM32CubeProgrammer, whose `STM32_Programmer_CLI` has to be
on the path. The console is the ST-LINK's serial port, at 115200 baud:

```text
*** Booting Zephyr OS build v4.5.1 ***
WARNING: Using an insecure PSA ITS encryption key provider.
[00:00:00.055,000] <inf> phy_mii: PHY (0) ID 7C131
[00:00:00.067,000] <wrn> secure_storage: Using an insecure PSA ITS encryption key provider.
[00:00:00.182,000] <inf> fs_zms: 2 Sectors of 262144 bytes
[00:00:00.182,000] <inf> fs_zms: alloc wra: 0, 3de50
[00:00:00.182,000] <inf> fs_zms: data wra: 0, 1787
started on nucleo_f767zi/stm32f767xx: start 40, reset cause: software
https server started on port 443
[00:00:01.757,000] <inf> phy_mii: PHY (0) Link speed 100 Mb, full duplex
```

The page is on port 443 of the board's address. The check is given the
board's name, which is the name it checks the certificate for:

```sh
python scripts/check_page.py --address 192.0.2.10 --port 443 --name zephyr-nucleo
```

For the board the collector listens on the PC's address on the board's
network, and the PC's firewall has to let the board reach port 6514 there:

```sh
python collector/collector.py --bind 192.0.2.1 \
  --tls-certificate certificates/collector.pem \
  --tls-key certificates/collector-key.pem --client-ca certificates/ca.pem
```

A board that starts before its SNTP server has answered does not yet know
the time, and until it does it cannot tell that the collector's certificate
is in date, so it refuses the collector. The records wait. Once the time is
known the collector shows them: the start, with no timestamp and
`isSynced="0"`, and records of the logger's own that say a handshake failed
and delivery was restored.

## In VS Code

Open the repository's folder. `.vscode/` gives the C/C++ extension the
compile commands the build writes, so that it finds Zephyr's headers and the
generated ones, and defines tasks for the commands above (Terminal, Run
Task). The tasks run `west`, so start VS Code from a shell in which the
workspace's virtual environment is active.

## What is where

| Path | Holds |
| --- | --- |
| `west.yml` | the workspace: Zephyr and the modules the application builds against |
| `app/VERSION` | the application's version, which the page shows and its records carry |
| `app/prj.conf` | what the application turns on in Zephyr, and why |
| `app/boards/` | what differs by board: its name and addresses, and the flash and its partitions |
| `app/src/` | the application |
| `app/mbedtls/` | what turns on Mbed TLS's locking, for an application with two threads in TLS |
| `app/sample.yaml` | the scenario twister builds and runs |
| `certificates/` | the script that makes the example's certificates |
| `scripts/check_page.py` | fetches the page, tries the login, changes a setting and restores it, and signs out |
| `scripts/check_under_qemu.py` | runs a built image under QEMU and checks its page, that a setting outlasts a restart, that records made with no collector wait encrypted on the flash through a restart, and that they follow the collector when its setting is changed |
| `scripts/app_version.py` | reads `app/VERSION`, for the two checks above |
| `scripts/sntp_responder.py` | answers SNTP with the PC's time, for a check or a desk with no NTP server in reach |
| `collector/` | a small syslog collector, which prints the records the device sends |

## An example's shortcuts

They keep the example small, and none of them suits a product.

- Every device built from one run of `make_certificates.py` has the same
  certificate, and its private key is in the image.
- There is one user, with the password in the source.
- Signing out ends every session, and not only the browser's own: the device
  keeps no list of sessions to strike one from.
- Under QEMU, random numbers come from Zephyr's generator for tests, and the
  flash is a file on the PC. The build warns of the first.
- Secure storage encrypts what it keeps under a key that whoever holds the
  device can work out. The build warns of it. The store's key is kept there,
  so the same person can read the records the store holds. A product gives
  secure storage a key the hardware protects.
- The login form's percent-encoding is not undone, so the user name and the
  password are limited to characters a browser sends as they are.
- The collector's host is a setting of at most 63 characters, where a name
  in DNS may have 253.

## License

This example's own code is [0BSD](LICENSE) - completely open, no conditions.

Zephyr and the modules `west.yml` names are fetched by `west update` under
their own licenses, and are not redistributed here.

SolidSyslog is one of them. It is offered under three alternative licenses,
which its own
[LICENSE.md](https://github.com/cososo-ltd/solid-syslog/blob/main/LICENSE.md)
sets out.
