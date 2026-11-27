# Build macOS App and DMG

Run these commands from the extracted source directory.

## Build the app

Set the scheme and flavor for the architecture you want.

| Mac | Scheme | Flavor |
| --- | --- | --- |
| Apple Silicon | DeSmuME (macOS App; AppleSilicon -- Latest Xcode) | apple-silicon |
| Intel | DeSmuME (macOS App; Intel64 -- Latest Xcode) | intel |

```sh
scheme='DeSmuME (macOS App; AppleSilicon -- Latest Xcode)'
flavor=apple-silicon
build="$PWD/build/$flavor"
xcodebuild build \
  -project 'desmume/src/frontend/cocoa/DeSmuME (Latest).xcodeproj' \
  -scheme "$scheme" -configuration Release \
  -destination 'generic/platform=macOS' \
  -derivedDataPath "$build/derived" SYMROOT="$build/products" OBJROOT="$build/obj"

app="$build/products/Release/DeSmuME.app"
codesign --verify --deep --strict "$app"
```

## Package the DMG

```sh
bash desmume/src/frontend/cocoa/build_dmg.sh \
  --app-path "$app" --flavor "$flavor"
hdiutil verify "releases/DeSmuME-$flavor.dmg"
```
