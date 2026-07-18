#include "Test.hpp"
#include "platform/macos/MacDisk.hpp"

#include <vector>

namespace lt::test
{
namespace
{

void maps_iokit_disk_properties()
{
    MacDiskProperties properties;
    properties.bsd_name = "disk7";
    properties.model = "Example SSD Media";
    properties.vendor = "Example";
    properties.size_bytes = 1024 * 1024;
    properties.bytes_read = 4096;
    properties.bytes_written = 8192;
    properties.read_operations = 11;
    properties.write_operations = 13;
    properties.read_time_ns = 2'000'000;
    properties.write_time_ns = 3'000'000;
    properties.removable = true;

    auto const disk = mac_disk_sample_from_properties(properties);
    require(disk.has_value(), "mac disk properties should produce a disk sample");
    require(disk->name == "disk7", "mac disk name mismatch");
    require(disk->size_bytes == 1024 * 1024, "mac disk size mismatch");
    require(disk->reads_completed == 11, "mac disk reads mismatch");
    require(disk->writes_completed == 13, "mac disk writes mismatch");
    require(disk->sectors_read == 8, "mac disk read sectors mismatch");
    require(disk->sectors_written == 16, "mac disk written sectors mismatch");
    require(disk->read_ms == 2, "mac disk read time mismatch");
    require(disk->write_ms == 3, "mac disk write time mismatch");
    require(disk->removable, "mac disk removable mismatch");
    require(disk->model == "Example SSD Media", "mac disk model mismatch");
}

void skips_anonymous_iokit_disk()
{
    MacDiskProperties properties;
    properties.size_bytes = 1024;

    require(!mac_disk_sample_from_properties(properties).has_value(), "anonymous mac disk should be skipped");
}

void appends_mount_disk_fallbacks()
{
    std::vector<DiskSample> disks;
    DiskSample existing;
    existing.name = "disk0";
    disks.push_back(existing);

    MountSample root;
    root.source = "/dev/disk0";
    root.total_bytes = 10;

    MountSample data;
    data.source = "/dev/disk1s1";
    data.total_bytes = 20;

    MountSample pseudo;
    pseudo.source = "devfs";
    pseudo.total_bytes = 30;

    append_macos_mount_disks(disks, {root, data, pseudo});

    require(disks.size() == 2, "mac mount disk fallback size mismatch");
    require(disks[1].name == "/dev/disk1s1", "mac mount disk fallback name mismatch");
    require(disks[1].size_bytes == 20, "mac mount disk fallback size mismatch");
    require(disks[1].partition, "mac mount disk fallback should be partition");
}

void reads_iokit_disks()
{
    auto const disks = MacDiskProvider().read_disks();
    require(!disks.empty(), "mac disk provider should expose IOKit disks");
}

} // namespace

void mac_disk_tests(std::vector<Case>& cases)
{
    cases.push_back({"mac disk maps iokit properties", maps_iokit_disk_properties});
    cases.push_back({"mac disk skips anonymous iokit disk", skips_anonymous_iokit_disk});
    cases.push_back({"mac disk appends mount fallbacks", appends_mount_disk_fallbacks});
    cases.push_back({"mac disk reads iokit disks", reads_iokit_disks});
}

} // namespace lt::test
