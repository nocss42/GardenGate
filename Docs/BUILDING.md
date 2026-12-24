# Building

### DepotDownloader CI Setup

For DepotDownloader CI authentication to work, you must first log in locally and download something using DepotDownloader with the `-remember-password` flag. This generates the `account.config` file containing your saved authentication data.

Configure the following repository secrets:

- `STEAM_USERNAME` — your Steam username.
- `STEAM_CONFIG` — your Base64-encoded `account.config` contents.

Generate the Base64 value with:

#### windows
```powershell
[Convert]::ToBase64String([IO.File]::ReadAllBytes((Get-ChildItem "$env:LOCALAPPDATA\IsolatedStorage\*\*\Url.*\AssemFiles\account.config" | Select-Object -First 1).FullName))
```

```sh
# linux
base64 -w 0 ~/.local/share/IsolatedStorage/*/*/Url.*/AssemFiles/account.config
```

Copy the command's output and paste it into the `STEAM_CONFIG` secret.

## Windows

### DLL

```sh
cd DLL
cmake . -B build -G "Visual Studio 18 2026"
cmake --build build --config Release --parallel %NUMBER_OF_PROCESSORS%
```

### Launcher

```sh
cd Launcher
cmake . -B build -G "Visual Studio 18 2026"
cmake --build build --config Release --parallel %NUMBER_OF_PROCESSORS%
```

## Linux
### DLL

```sh
cd DLL
export WINDOWS_SDK_PATH="$HOME/my_msvc/opt/msvc"
mkdir -p $WINDOWS_SDK_PATH
git clone https://github.com/mstorsjo/msvc-wine "$(dirname "$WINDOWS_SDK_PATH")/msvc-wine"
"$(dirname "$WINDOWS_SDK_PATH")/msvc-wine/vsdownload.py" --accept-license --dest $WINDOWS_SDK_PATH
"$(dirname "$WINDOWS_SDK_PATH")/msvc-wine/install.sh" $WINDOWS_SDK_PATH
export PATH=$WINDOWS_SDK_PATH/bin/x64:$PATH
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DWINDOWS_SDK_PATH=$WINDOWS_SDK_PATH -DCMAKE_TOOLCHAIN_FILE=./toolchain-linux-winsdk.cmake
cmake --build build --config Release --parallel "$(nproc)"
```

### Launcher

```sh
cd Launcher
cmake . -B build -DCMAKE_TOOLCHAIN_FILE=../toolchain-mingw64.cmake
cmake --build build --config Release --parallel "$(nproc)"
```

See [the workflows](../.github/workflows/)
