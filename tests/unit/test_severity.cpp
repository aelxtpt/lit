#include "Test.hpp"
#include "core/Severity.hpp"

namespace lt::test
{

namespace
{

void assigns_scores_between_zero_and_one()
{
    std::vector<ProcessRow> rows(2);
    rows[0].metrics.cpu_percent = 100.0;
    rows[0].metrics.rss_bytes = 500;
    rows[0].metrics.read_bytes_per_sec = 10;
    rows[0].metrics.write_bytes_per_sec = 20;
    rows[1].metrics.cpu_percent = 0.0;
    rows[1].metrics.rss_bytes = 100;

    assign_severity_scores(rows, 1000);

    require(rows[0].metrics.severity_score > rows[1].metrics.severity_score, "busy process should score higher");
    require(rows[0].metrics.severity_score <= 1.0, "score upper bound");
    require(rows[1].metrics.severity_score >= 0.0, "score lower bound");
}

} // namespace

void severity_tests(std::vector<Case>& cases)
{
    cases.push_back({"assign severity scores", assigns_scores_between_zero_and_one});
}

} // namespace lt::test
