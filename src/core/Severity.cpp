#include "core/Severity.hpp"

#include <algorithm>

namespace lt
{

namespace
{

double ratio(double value, double max_value)
{
    if (max_value <= 0.0)
    {
        return 0.0;
    }
    return std::clamp(value / max_value, 0.0, 1.0);
}

} // namespace

void assign_severity_scores(std::vector<ProcessRow>& rows, uint64_t total_memory_bytes)
{
    uint64_t max_read = 0;
    uint64_t max_write = 0;
    for (auto const& row : rows)
    {
        max_read = std::max(max_read, row.metrics.read_bytes_per_sec);
        max_write = std::max(max_write, row.metrics.write_bytes_per_sec);
    }

    for (auto& row : rows)
    {
        double const cpu = ratio(row.metrics.cpu_percent, 100.0);
        double const memory = total_memory_bytes == 0 ? 0.0
                                                      : ratio(static_cast<double>(row.metrics.rss_bytes),
                                                              static_cast<double>(total_memory_bytes));
        double const read = ratio(static_cast<double>(row.metrics.read_bytes_per_sec), static_cast<double>(max_read));
        double const write =
                ratio(static_cast<double>(row.metrics.write_bytes_per_sec), static_cast<double>(max_write));
        double const gpu = ratio(row.metrics.gpu_percent, 100.0);

        row.metrics.severity_score =
                std::clamp((cpu * 0.35) + (memory * 0.25) + (read * 0.15) + (write * 0.15) + (gpu * 0.10), 0.0, 1.0);
    }
}

} // namespace lt
