# Making a release

1. Set the version in `CMakeLists.txt`, `include/vetted.hpp`, `README.md` and
   `packaging/vcpkg/vetted-hpp/vcpkg.json`. In `CHANGELOG.md`, change
   `Unreleased` to the version and the date. The Conan recipe reads the version
   from `CMakeLists.txt`. In the header, the version is in the macros and in the
   name of the inline namespace.
2. Compare them with the tag that you are about to make. This names each file
   that is different:

   ```sh
   cmake -DTAG=v1.2.3 -P tests/check_version.cmake
   ```
3. Push the branch, and wait until CI passes.
4. Make the tag and push it. CI runs again. If every job passes, it creates the
   GitHub release, with that section of the changelog and `vetted.hpp`.

A patch release does not change the API. Before 1.0, a minor release can. List
each such change under "Changes that can break your code".

## The public registries

The port and the recipe in this repository build from a checkout. A registry
builds from the archive of a tag, so it needs a hash of that archive:

```sh
curl -L https://github.com/aedrax/vetted.hpp/archive/refs/tags/v1.2.3.tar.gz | sha512sum   # sha256sum for Conan
```

- **vcpkg:** copy `packaging/vcpkg/vetted-hpp` to `ports/` in a fork of
  [microsoft/vcpkg](https://github.com/microsoft/vcpkg). In `portfile.cmake`,
  replace the line that sets `SOURCE_PATH`:

  ```cmake
  vcpkg_from_github(
      OUT_SOURCE_PATH SOURCE_PATH
      REPO aedrax/vetted.hpp
      REF "v${VERSION}"
      SHA512 <the hash>
      HEAD_REF main
  )
  ```

  vcpkg takes a project after
  [six months of public development](https://learn.microsoft.com/vcpkg/contributing/maintainer-guide#packaged-projects-should-be-mature).
- **Conan:** open a pull request in
  [conan-center-index](https://github.com/conan-io/conan-center-index). It keeps
  the version and the hash in a `conandata.yml`, next to the recipe.
