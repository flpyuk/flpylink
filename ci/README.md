# FlpyLink native checks

Use [the release guide](../docs/RELEASES.md) for the active Linux workflow,
[the Mac guide](../docs/MACOS.md) for the manual internal candidate, and
`python3 -B ci/test-release.py` for offline policy tests. With LLVM installed,
`python3 -B ci/test_macos.py --llvm` also examines SDK-free Mach-O fixtures
without launching them. No Windows package is generated.

## Legacy Remmina Docker images

These upstream GTK images are not the FlpyLink Qt build or release path.

To update/push images you need permissions for this repository:

https://gitlab.com/Remmina/Remmina/container_registry/

To build and push:

```shell
# cd where is the Dockerfile
# login with your Gitlab account and a personal access token
docker build -t registry.gitlab.com/remmina/remmina/ubuntu:20.04 --no-cache --force-rm --compress .
docker push registry.gitlab.com/remmina/remmina/ubuntu:20.04
```


