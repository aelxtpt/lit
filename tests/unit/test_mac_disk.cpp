#include "Test.hpp"
#include "platform/macos/MacDisk.hpp"

#include <chrono>
#include <cmath>
#include <vector>

namespace lt::test
{
namespace
{

bool near(double lhs, double rhs)
{
    return std::fabs(lhs - rhs) < 0.0001;
}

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

void assigns_disk_rates_from_counter_deltas()
{
    DiskSample previous;
    previous.sectors_read = 100;
    previous.sectors_written = 200;
    previous.reads_completed = 10;
    previous.writes_completed = 20;
    previous.read_ms = 100;
    previous.write_ms = 200;

    DiskSample current = previous;
    current.sectors_read += 4;
    current.sectors_written += 8;
    current.reads_completed += 10;
    current.writes_completed += 4;
    current.read_ms += 50;
    current.write_ms += 20;

    assign_macos_disk_rates(current, previous, std::chrono::duration<double>(2.0));

    require(current.read_bytes_per_sec == 1024, "mac disk read rate mismatch");
    require(current.write_bytes_per_sec == 2048, "mac disk write rate mismatch");
    require(current.read_iops == 5.0, "mac disk read iops mismatch");
    require(current.write_iops == 2.0, "mac disk write iops mismatch");
    require(near(current.utilization_percent, 3.5), "mac disk busy percent mismatch");
    require(current.avg_read_latency_ms == 5.0, "mac disk read latency mismatch");
    require(current.avg_write_latency_ms == 5.0, "mac disk write latency mismatch");
}

void leaves_rates_zero_on_counter_reset()
{
    DiskSample previous;
    previous.sectors_read = 100;
    previous.sectors_written = 200;
    previous.reads_completed = 10;
    previous.writes_completed = 20;
    previous.read_ms = 100;
    previous.write_ms = 200;

    DiskSample current;
    current.sectors_read = 5;
    current.sectors_written = 6;
    current.reads_completed = 2;
    current.writes_completed = 3;
    current.read_ms = 10;
    current.write_ms = 12;

    assign_macos_disk_rates(current, previous, std::chrono::duration<double>(2.0));

    require(current.read_bytes_per_sec == 0, "mac disk reset read rate should be zero");
    require(current.write_bytes_per_sec == 0, "mac disk reset write rate should be zero");
    require(current.read_iops == 0.0, "mac disk reset read iops should be zero");
    require(current.write_iops == 0.0, "mac disk reset write iops should be zero");
    require(current.utilization_percent == 0.0, "mac disk reset busy percent should be zero");
    require(current.avg_read_latency_ms == 0.0, "mac disk reset read latency should be zero");
    require(current.avg_write_latency_ms == 0.0, "mac disk reset write latency should be zero");
}

void clamps_disk_busy_percent()
{
    DiskSample previous;
    previous.read_ms = 100;
    previous.write_ms = 200;

    DiskSample current = previous;
    current.read_ms += 750;
    current.write_ms += 750;

    assign_macos_disk_rates(current, previous, std::chrono::duration<double>(1.0));

    require(current.utilization_percent == 100.0, "mac disk busy percent should be clamped");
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
    cases.push_back({"mac disk assigns rates from counter deltas", assigns_disk_rates_from_counter_deltas});
    cases.push_back({"mac disk leaves rates zero on counter reset", leaves_rates_zero_on_counter_reset});
    cases.push_back({"mac disk clamps busy percent", clamps_disk_busy_percent});
    cases.push_back({"mac disk reads iokit disks", reads_iokit_disks});
}

} // namespace lt::test
