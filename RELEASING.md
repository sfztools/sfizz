# Releasing

The releases of [sfizz] and [sfizz-plugins] are tags of their `main` branch.
Pushing a tag is enough: the CI builds the packages and publishes the release.
Release the library first if the plugins need its new version.

1. Update the versions with a pull request:
    - The version in `CMakeLists.txt`. The CI refuses to publish a tag which doesn't match it.
    - The title of the "Unreleased" section in `CHANGELOG.md`.
    - In sfizz, the `@since` version numbers in the Doxygen comments of the public API, if some are
      missing or wrong. `git diff x.y.z HEAD -- src/sfizz.h` shows what changed since the tag `x.y.z`.
    - In sfizz-plugins, the commit of the library in `cmake/SfizzPluginsDeps.cmake`, and the LV2 version
      numbers in `plugins/lv2/CMakeLists.txt`. The comments there tell how they change.
2. Once it is merged, tag `main`, with the version number as the message of the tag:

    ```bash
    git checkout main
    git pull
    git tag -a x.y.z -m x.y.z
    git push origin x.y.z
    ```

3. Let the CI run. It checks that the tag is on `main`, builds and tests everything, then publishes the release.
   If something fails before that, correct it on `main`.
   Once a release is published, its files can't be changed and the name of its tag can't be used again:
   a correction needs a new version number.
4. Increment the version number, to distinguish the release from the development builds after it.

To try the process before a release, use a tag with a suffix such as `x.y.z-rc1`. It publishes a prerelease.
The version in `CMakeLists.txt` stays `x.y.z`.

[sfizz]:         https://github.com/sfztools/sfizz/
[sfizz-plugins]: https://github.com/sfztools/sfizz-plugins/
