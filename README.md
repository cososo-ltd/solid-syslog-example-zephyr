# solid-syslog-example-zephyr

A small Zephyr application of the kind SolidSyslog is added to: a networked
device that serves one page over HTTPS and takes a login. It is the first
commit of an example of adding
[SolidSyslog](https://github.com/cososo-ltd/solid-syslog) to a Zephyr
application, and as it stands it has no SolidSyslog in it. The commits after
it add it.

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
the build. There is one, the location: a line of text the page shows. A
setting that is changed outlasts a restart, and a button restores every
setting to the value the build gave it, which for the location is
`CONFIG_EXAMPLE_LOCATION`. A setting sent with no session is refused, and so
is one the device cannot take, and neither changes anything.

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

One part of it is there for what a device of this kind gains next. Zephyr
builds Mbed TLS and PSA Crypto with no locking, which is sound while one
thread makes every TLS connection. Here the HTTP server's thread makes them
all, so the application as it stands does not need locks, and nothing in it
fails without them. A product of this kind soon has a second thread in TLS: a
logger, an MQTT client, an update client. One thread interrupting the other
inside the library then corrupts its heap. So `app/mbedtls/` turns the
library's own locking on, and `app/src/crypto_locks.c` gives it Zephyr's
mutex to lock with. Zephyr does not supply these yet.
[Its pull request 124684](https://github.com/zephyrproject-rtos/zephyr/pull/124684)
will, to the same design, and these files go when the application's Zephyr
has it.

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
west init -m https://github.com/cososo-ltd/solid-syslog-example-zephyr --mr wip/next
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

```sh
west build -p auto -b mps2/an385 app
west build -t run
```

The console shows the device start:

```text
*** Booting Zephyr OS build v4.5.1 ***
WARNING: Using an insecure PSA ITS encryption key provider.
started on mps2/an385: start 1, reset cause: not known
made the session key
https server started on port 443
```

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

Ctrl+A then X stops QEMU.

The application reaches its network through QEMU's user-mode network. On
Linux the QEMU that comes with the Zephyr SDK has one. On Windows and macOS it
does not: install QEMU itself and set `QEMU_BIN_PATH` to the directory that
holds `qemu-system-arm` before the first build.

## Run it on the NUCLEO-F767ZI

`app/boards/nucleo_f767zi.conf` holds placeholder addresses. Give the board's
own when building:

```sh
west build -p auto -b nucleo_f767zi app -- \
  -DCONFIG_NET_CONFIG_MY_IPV4_ADDR=\"192.0.2.10\" \
  -DCONFIG_NET_CONFIG_MY_IPV4_NETMASK=\"255.255.255.0\" \
  -DCONFIG_NET_CONFIG_MY_IPV4_GW=\"192.0.2.1\" \
  -DCONFIG_NET_CONFIG_SNTP_INIT_SERVER=\"192.0.2.1\"
west flash
```

`west flash` uses STM32CubeProgrammer, whose `STM32_Programmer_CLI` has to be
on the path. The console is the ST-LINK's serial port, at 115200 baud:

```text
*** Booting Zephyr OS build v4.5.1 ***
WARNING: Using an insecure PSA ITS encryption key provider.
started on nucleo_f767zi/stm32f767xx: start 2, reset cause: reset pin
https server started on port 443
```

The page is on port 443 of the board's address. The check is given the
board's name, which is the name it checks the certificate for:

```sh
python scripts/check_page.py --address 192.0.2.10 --port 443 --name zephyr-nucleo
```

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
| `app/VERSION` | the application's version, which the page shows |
| `app/prj.conf` | what the application turns on in Zephyr, and why |
| `app/boards/` | what differs by board: its name and addresses, and the flash and its partitions |
| `app/src/` | the application |
| `app/mbedtls/` | what turns on Mbed TLS's locking, which an application with two threads in TLS needs |
| `app/sample.yaml` | the scenario twister builds and runs |
| `certificates/` | the script that makes the example's certificates |
| `scripts/check_page.py` | fetches the page, tries the login, changes a setting and restores it, and signs out |
| `scripts/check_under_qemu.py` | runs a built image under QEMU and checks its page, and that a session and a setting outlast a restart |
| `scripts/app_version.py` | reads `app/VERSION`, for the check of the page |
| `scripts/sntp_responder.py` | answers SNTP with the PC's time, for a check or a desk with no NTP server in reach |
| `collector/` | a small syslog collector, for the commits that add SolidSyslog |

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
  device can work out. The build warns of it.
- The login form's percent-encoding is not undone, so the user name and the
  password are limited to characters a browser sends as they are.

## License

This example's own code is [0BSD](LICENSE) - completely open, no conditions.

Zephyr and the modules `west.yml` names are fetched by `west update` under
their own licenses, and are not redistributed here.
