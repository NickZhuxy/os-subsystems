set -eu
d=results/$(date -u +%Y%m%dT%H%M%SZ)-mount-trace
mkdir "$d"
echo "$d"|tee work/deeper/t
docker run --rm --cpus=4 --memory=4g --security-opt seccomp=unconfined --security-opt apparmor=unconfined --device /dev/fuse --cap-add SYS_ADMIN -e OS_FS_TEST_FUSE=1 -v "$PWD:/checkout:ro" os-subsystems-dev:local sh /checkout/scripts/container.sh sh -ec '
sed -i "s/foreground\\[\\] = \"-f\"/foreground[] = \"-d\"/" fs/fuse_main.cpp
sed -i "s/none thread/none/;s/1 2 3/1 2 3 4 5/" scripts/mount_overlap.sh
sh scripts/mount_overlap.sh' >work/deeper/debug.log 2>&1
