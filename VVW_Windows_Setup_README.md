# Vampires vs Werewolves — Windows Setup, Build, Test, and Run Guide

This README is the starting point for setting up the supplied C++ agent on a
64-bit Windows computer. It covers the NGS-backed client, its C++ tests, the
local mock-server test, a direct connection to a remote game server, and the
optional Windows self-play benchmark.

## 1. What is included

The project is arranged as sibling directories. **Keep this layout intact**:

```text
VampiresvsWerewolvesAI-sb-new/
├── common/                 Shared game types and decision-engine interface
├── ngs/                    NGS decision engine, evaluation, search, and tests
├── vvws_cpp_client/        TCP client, CMake build, and protocol tests
│   └── dist/
│       └── windows-x64/    Optional distributable Windows executable
├── docs/                   Implementation and architecture documentation
└── tools/
    └── self_play_benchmark/ Windows benchmark runner and Python tests
```

The `vvws_cpp_client/CMakeLists.txt` file builds the NGS sources into the
`vvws_ngs` library and links that library into `vvws_client.exe`. The client
therefore uses the NGS-backed decision engine in this source package.

The following are **not included** in this source ZIP and must be obtained
separately from the course/competition provider if you need to run a local
server benchmark:

- The official game-server executable and its adjacent `.exe.config` file.
- The map file referenced by the server configuration.

You do not need those server files to compile the agent or run the local mock
protocol tests. You also do not need them when connecting to a professor-hosted
remote server.

## 2. Choose the Windows workflow

| Goal | What to install/use |
|---|---|
| Build the agent and run C++ tests | Visual Studio Build Tools + CMake |
| Run the Python tests | Python 3.10 or newer |
| Run one client against a remote server | A built `vvws_client.exe`, server IP, and server TCP port |
| Run local self-play against the official server | Official server files + map + two client command entries + Python 3.10 or newer |

A prebuilt `vvws_client.exe` can be run without installing CMake, a compiler,
Python, or Git. Those tools are required only for source builds and/or tests.

## 3. Install dependencies

### 3.1 Required for a source build: Visual Studio C++ Build Tools

1. Download **Build Tools for Visual Studio** from the
   [Visual Studio downloads page](https://visualstudio.microsoft.com/downloads/).
2. Run the installer and select the **Desktop development with C++** workload.
3. In the workload's installation details, ensure the following are selected:
   - MSVC x64/x86 C++ build tools.
   - A Windows 10 or Windows 11 SDK.
   - CMake tools for Windows, if offered (the separate CMake installation in
     the next step is also supported).
4. Complete installation. Restart Windows if the installer requests it.

Use the **x64** compiler/toolchain. The build commands below assume a 64-bit
Windows environment.

### 3.2 Required for a source build: CMake 3.16 or newer

The project declares `cmake_minimum_required(VERSION 3.16)`.

1. Download the Windows x64 installer from
   [CMake Downloads](https://cmake.org/download/).
2. During installation, enable the option to add CMake to `PATH`.
3. Close and reopen PowerShell or Developer PowerShell.

Verify:

```powershell
cmake --version
```

### 3.3 Required only for Python tests and the optional local benchmark: Python 3.10 or newer

1. Install Python 3.10+ from the
   [official Windows downloads page](https://www.python.org/downloads/windows/).
2. Enable the Python launcher (`py`) when offered by the installer.
3. Open a new PowerShell window.

Verify:

```powershell
py -3 --version
```

Python is not required to compile the C++ agent or launch a prebuilt executable. It is
needed for the Python mock-server test and the optional local self-play benchmark.
The benchmark runner and its tests use Python's standard library. **There is no
`pip install` step and no `requirements.txt` for this project.**

### 3.4 Optional: Git

Git is only needed if you are cloning or updating a Git repository. It is not
needed when working from the supplied ZIP. Download it from
[git-scm.com](https://git-scm.com/download/win).

## 4. Extract the project without changing its layout

1. Extract `VampiresvsWerewolvesAI-sb-new.zip` to a short path, for example:

   ```text
   C:\Projects\VampiresvsWerewolvesAI-sb-new\
   ```

2. Confirm that these paths exist:

   ```text
   C:\Projects\VampiresvsWerewolvesAI-sb-new\common\
   C:\Projects\VampiresvsWerewolvesAI-sb-new\ngs\
   C:\Projects\VampiresvsWerewolvesAI-sb-new\vvws_cpp_client\CMakeLists.txt
   C:\Projects\VampiresvsWerewolvesAI-sb-new\tools\self_play_benchmark\benchmark.py
   ```

3. Do not copy only `vvws_cpp_client/` to another location. Its CMake file
   expects `common/` and `ngs/` to remain beside it.

The commands below use the example path. Replace it with the path where you
actually extracted the project.

## 5. Build the Windows client with MSVC (recommended)

### 5.1 Open the correct terminal

Open **Developer PowerShell for Visual Studio** from the Start menu. This
loads the MSVC compiler environment. A normal PowerShell window may not know
where `cl.exe` is located.

Check the compiler and CMake:

```powershell
cl
cmake --version
```

The `cl` command should display Microsoft C/C++ compiler information. It may
also print a message that no input files were given; that is normal for this
check.

### 5.2 Configure the project

```powershell
Set-Location C:\Projects\VampiresvsWerewolvesAI-sb-new\vvws_cpp_client

cmake -S . -B build\windows-msvc -A x64 -DBUILD_TESTING=ON
```

CMake must be run from `vvws_cpp_client/`, because its targets refer to the
sibling `common/` and `ngs/` directories using relative paths.

### 5.3 Compile the agent and test executables

```powershell
cmake --build build\windows-msvc --config Release --clean-first --parallel
```

The client executable should be created at:

```text
vvws_cpp_client\build\windows-msvc\Release\vvws_client.exe
```

### 5.4 Run all C++ tests

```powershell
ctest --test-dir build\windows-msvc -C Release --output-on-failure
```

The current CMake configuration registers **15 CTest tests**, including the
C++ unit tests and `cpp_client_protocol`, an integration test that launches
the compiled client against a local mock TCP server. All tests must pass before
using the build for a game or benchmark.

### 5.5 Optional independent Python mock-server test

This second protocol test uses a Python mock server and launches the compiled
Windows executable:

```powershell
py -3 .\tests\mock_server_test.py .\build\windows-msvc\Release\vvws_client.exe
```

Expected final line:

```text
PASS: NME, fragmented packet reads, setup, MOV, END and BYE
```

This test is local and does not connect to the official game server.

### 5.6 Prepare a distributable Windows executable for submission

After the build and tests pass, copy **only the finished executable** to a
stable distribution folder. Do not commit the generated `build/` directory.
The build directory contains CMake caches, object files, intermediate
libraries, test binaries, and other machine-specific outputs; it is not the
submission artifact.

Run these commands from `vvws_cpp_client/` in Developer PowerShell:

```powershell
New-Item -ItemType Directory -Force .\dist\windows-x64 | Out-Null

Copy-Item `
  .\build\windows-msvc\Release\vvws_client.exe `
  .\dist\windows-x64\vvws_client.exe `
  -Force

Get-Item .\dist\windows-x64\vvws_client.exe |
  Select-Object Name, Length, LastWriteTime
```

`Copy-Item -Force` replaces an earlier executable in the distribution folder.
Close any running client process before copying. The distributable path is:

```text
vvws_cpp_client\dist\windows-x64\vvws_client.exe
```

#### Allow only the distributable executable through `.gitignore`

The repository `.gitignore` intentionally ignores build directories and
compiled executables. Keep those general exclusions. Add these exceptions at
the **end of the repository-root `.gitignore`** so Git can track only the
reviewed distributable executable:

```gitignore
# Keep the distributable Windows x64 client; continue ignoring build outputs
!vvws_cpp_client/dist/
!vvws_cpp_client/dist/windows-x64/
!vvws_cpp_client/dist/windows-x64/vvws_client.exe
```

From the repository root, verify that Git no longer ignores the file:

```powershell
git check-ignore -v vvws_cpp_client/dist/windows-x64/vvws_client.exe
git status --short
```

If `git check-ignore` prints a matching ignore rule, review the order of the
rules and ensure the three exceptions appear after the general `*.exe` rule.
No output from `git check-ignore` means the executable is not ignored.

Stage only the intended deliverables, rather than using `git add .`:

```powershell
git add .gitignore
git add vvws_cpp_client/dist/windows-x64/vvws_client.exe
```

Do **not** remove `build/` or `*.exe` from the general ignore rules, and do
not stage `vvws_cpp_client/build/`. The source, tests, documentation, and the
single distributable executable are sufficient; generated build outputs are
not required by the professor.

Before submission, verify the copied executable by launching it against the
provided test/remote server or by running the local mock-server test against
the copy itself:

```powershell
py -3 .\tests\mock_server_test.py .\dist\windows-x64\vvws_client.exe
```

A prebuilt MSVC executable may require the matching Microsoft Visual C++
Redistributable (x64) on the recipient's Windows machine. If Windows reports a
missing runtime DLL, install the supported Microsoft redistributable rather
than copying arbitrary DLLs from a development machine.

## 6. Run one client against a remote game server

Use this workflow when the professor/competition host provides the server and
you only need to launch your client. **Do not start a local game-server
executable for this remote test.**

1. Obtain the actual server IP address and TCP port from the server operator.
2. Open PowerShell in the folder containing `vvws_client.exe`.
3. Set the endpoint values. The following are placeholders; replace them:

   ```powershell
   $ServerIP = "<SERVER_IP>"
   $ServerPort = 5555
   ```

4. When permitted by the server operator, check TCP reachability:

   ```powershell
   Test-NetConnection -ComputerName $ServerIP -Port $ServerPort
   ```

   `TcpTestSucceeded : True` confirms that a TCP connection could be opened at
   the time of the check. It does **not** prove that the game protocol works.
   This check briefly opens and closes a connection; skip it if the operator
   does not permit test connections during the session.

5. Launch the client. When running from the folder containing the executable:

   ```powershell
   .\vvws_client.exe $ServerIP $ServerPort
   ```

   When running from the repository's `vvws_cpp_client/` directory using the
   packaged executable, use:

   ```powershell
   .\dist\windows-x64\vvws_client.exe $ServerIP $ServerPort
   ```

The client reads the final two command-line arguments as the server IP and
port. Keep the terminal open while the game session is active. The client
should log a TCP connection, receive the initial `SET`, `HUM`, `HME`, and `MAP`
setup messages, and then exchange `UPD` and `MOV` messages. A TCP connection
alone does not prove that the server accepted the submitted move.

Do not use `127.0.0.1` for a remote professor-hosted server. That address means
this same Windows computer.

## 7. Run local self-play against the official Windows server

This workflow is separate from Section 6. The benchmark runner launches one
local server process and two clients for each game. Use it only on a Windows
machine that has the official course server files and map installed.

### 7.1 Prepare the official server

Obtain the following from the course/competition provider:

- `VampiresVSWerewolvesGameServer.exe` (or the actual server executable name).
- Its adjacent `VampiresVSWerewolvesGameServer.exe.config` file.
- The map file referenced by the `Map` setting in that configuration.

Keep the server's supporting files in the server's own folder. The runner
starts the server with that folder as its working directory. Before running,
check the adjacent `.exe.config` and ensure:

- `PlayersCount` is `2`.
- `AutoRestart` is `False` (the runner starts a fresh server process per game).
- `ServerIP` and `ServerPort` are populated.
- `Map` points to an existing map file. Prefer an **absolute path** for the
  `Map` setting because the benchmark validates the map path before launching
  the server.
- `MaxGameDuration` is in `HH:MM:SS` or `MM:SS` format if set.

Do not start the server manually before running the benchmark. The configured
port must be free.

### 7.2 Create the benchmark configuration

Open a new PowerShell window and run:

```powershell
Set-Location C:\Projects\VampiresvsWerewolvesAI-sb-new\tools\self_play_benchmark
Copy-Item .\benchmark_config.example.json .\benchmark_config.json
notepad .\benchmark_config.json
```

Edit the JSON paths and endpoint values. Use forward slashes in JSON paths.
For current-agent-versus-current-agent self-play, point both client commands
to the same newly built executable:

```json
{
  "server_exe": "C:/VVW/server/VampiresVSWerewolvesGameServer.exe",
  "client_a": [
    "C:/Projects/VampiresvsWerewolvesAI-sb-new/vvws_cpp_client/dist/windows-x64/vvws_client.exe",
    "127.0.0.1",
    "5555"
  ],
  "client_b": [
    "C:/Projects/VampiresvsWerewolvesAI-sb-new/vvws_cpp_client/dist/windows-x64/vvws_client.exe",
    "127.0.0.1",
    "5555"
  ],
  "games": 2,
  "output_dir": "./benchmark_results",
  "alternate_connection_order": true,
  "startup_delay_seconds": 2.0,
  "inter_client_delay_seconds": 0.25,
  "server_timeout_seconds": 330,
  "client_exit_grace_seconds": 10
}
```

Replace the sample server path, client paths, IP, and port with your actual
values. The final two entries of **both** client arrays must exactly match
`ServerIP` and `ServerPort` in the server's `.exe.config`; the runner checks
this before starting a game. For a baseline-versus-candidate comparison, set
`client_a` and `client_b` to the two different executable paths.

### 7.3 Run the Python tests

From `tools/self_play_benchmark/`:

```powershell
py -3 -m unittest discover -s .\tests -v
```

These tests check benchmark configuration, result parsing, and analysis
functions. They do not start the official server.

### 7.4 Run the benchmark

```powershell
py -3 -u .\benchmark.py --config .\benchmark_config.json
```

The runner starts the server and both clients, waits for both client logs to
contain `END` and `BYE`, and saves a timestamped results directory under
`benchmark_results/`. A run normally contains:

```text
benchmark_results/
└── benchmark_YYYYMMDD_HHMMSS/
    ├── manifest.json
    ├── summary.csv
    ├── summary.json
    ├── game_001.json
    └── game_001/
        ├── server.log
        ├── server_trace.txt       (when a new/changed trace is found)
        ├── player_0.log
        └── player_1.log
```

Inspect `summary.csv`, `summary.json`, each `game_NNN.json`, and both player
logs. Confirm that both players initialized, received `END` and `BYE`, and that
there are no failures or timeouts. Review server trace availability and move
rejection/zero-move metrics rather than assuming they are zero.

**Important:** the verified `END`/`BYE` protocol does not expose a winner or
final board. This benchmark records protocol completion, server trace metrics,
MOV counts, and client decision latency; it does not calculate a trustworthy
win rate. A protocol-complete match is not proof of strategic success.

### 7.5 Optional NGS decision diagnostics

To enable the NGS diagnostic messages for one benchmark run:

```powershell
$env:VVW_NGS_DIAGNOSTICS = "1"
try {
    py -3 -u .\benchmark.py --config .\benchmark_config.json
}
finally {
    Remove-Item Env:VVW_NGS_DIAGNOSTICS -ErrorAction SilentlyContinue
}
```

The environment variable is inherited by the launched client processes. Keep
it unset for ordinary competition runs unless diagnostics are required.

## 8. Troubleshooting

| Symptom | What to check |
|---|---|
| `cmake` is not recognized | Reopen the terminal; confirm CMake was added to `PATH`. |
| `cl` is not recognized | Use Developer PowerShell for Visual Studio; confirm the Desktop development with C++ workload is installed. |
| CMake cannot find a compiler | Reopen Developer PowerShell for Visual Studio and verify the x64 MSVC tools are installed. Delete only the relevant `build/<toolchain>` directory and configure again if the cache was generated with a different compiler. |
| Build cannot find `common/` or `ngs/` | Restore the original sibling-directory layout and run CMake from `vvws_cpp_client/`. |
| CTest reports failures | Read the first failing test and full output. Do not use the build for a match until failures are resolved. |
| `py -3` is not recognized | Reinstall Python with the Python launcher, or use `python` if it resolves to Python 3.10+. |
| Python benchmark rejects a path | Use absolute paths in `benchmark_config.json` and in the server `.exe.config` `Map` setting. Check spelling and file permissions. |
| Server fails to start | Confirm the correct server executable, adjacent `.exe.config`, map file, server working folder, and that the configured port is free. Check any .NET runtime requirement supplied with the official server package. |
| Client cannot connect | Verify the IP/port, server listening state, network/VPN route, and firewall rules. Do not disable Windows Defender Firewall globally. |
| Client connects but receives no `SET` | The endpoint accepted TCP, but the game setup has not arrived. The server may be waiting for the other player or a scheduled match to begin. Check with the server operator. |
| Client receives setup but moves are rejected | TCP worked, but that does not prove the move packet or interpreted state is valid. Preserve client/server logs and inspect the server's rejection trace. |
| A DLL is missing when launching a prebuilt executable | An MSVC build may need Microsoft's matching x64 Visual C++ Redistributable. Obtain runtime installers only from Microsoft. |

## 9. Useful commands

Run from `vvws_cpp_client/` in Developer PowerShell:

```powershell
# Configure
cmake -S . -B build\windows-msvc -A x64 -DBUILD_TESTING=ON

# Build
cmake --build build\windows-msvc --config Release --clean-first --parallel

# Run all C++ tests
ctest --test-dir build\windows-msvc -C Release --output-on-failure

# Create or replace the distributable executable after a successful build/test
New-Item -ItemType Directory -Force .\dist\windows-x64 | Out-Null
Copy-Item .\build\windows-msvc\Release\vvws_client.exe .\dist\windows-x64\vvws_client.exe -Force

# Test the distributable copy with the local mock server
py -3 .\tests\mock_server_test.py .\dist\windows-x64\vvws_client.exe

# Launch one client using the distributable copy (replace endpoint values first)
$ServerIP = "192.0.2.10"
$ServerPort = 5555
.\dist\windows-x64\vvws_client.exe $ServerIP $ServerPort
```

Run from `tools/self_play_benchmark/` in PowerShell:

```powershell
# Run benchmark/parser unit tests
py -3 -m unittest discover -s .\tests -v

# Run self-play (after configuring benchmark_config.json)
py -3 -u .\benchmark.py --config .\benchmark_config.json
```

## 10. Additional project documentation

- [`docs/VVW_Implementation_README.md`](docs/VVW_Implementation_README.md) — **implementation reference for the project reviewer**. It describes the architecture, NGS-inspired search, opponent history, evaluation, strategy roles, important source files, and test coverage.
- [`tools/self_play_benchmark/README.md`](tools/self_play_benchmark/README.md) — **optional developer documentation** for the benchmark and TCP-capture utilities in `tools/self_play_benchmark/`. It is only relevant when running those optional tools; it is not required to build the C++ agent, run its CTest suite, or launch the supplied Windows executable against a remote server. Benchmark outputs are generated locally and are not included in this source package.
