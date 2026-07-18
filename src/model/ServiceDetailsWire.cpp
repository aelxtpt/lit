#include "model/ServiceDetailsWire.hpp"

#include <initializer_list>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

namespace lt
{
namespace
{

constexpr std::string_view wire_header = "OIT-SERVICE-DETAILS-V1";

std::string escape_field(std::string_view value)
{
    std::string out;
    out.reserve(value.size());
    for (char const c : value)
    {
        switch (c)
        {
            case '\\':
                out += "\\\\";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                out += c;
                break;
        }
    }
    return out;
}

std::string unescape_field(std::string_view value)
{
    std::string out;
    out.reserve(value.size());
    bool escaped = false;
    for (char const c : value)
    {
        if (!escaped && c == '\\')
        {
            escaped = true;
            continue;
        }

        if (!escaped)
        {
            out += c;
            continue;
        }

        switch (c)
        {
            case 't':
                out += '\t';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case '\\':
                out += '\\';
                break;
            default:
                out += c;
                break;
        }
        escaped = false;
    }

    if (escaped)
    {
        out += '\\';
    }
    return out;
}

std::vector<std::string> split_tabs(std::string_view line)
{
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (start <= line.size())
    {
        auto const end = line.find('\t', start);
        if (end == std::string_view::npos)
        {
            fields.emplace_back(unescape_field(line.substr(start)));
            break;
        }

        fields.emplace_back(unescape_field(line.substr(start, end - start)));
        start = end + 1;
    }
    return fields;
}

bool require_fields(std::vector<std::string> const& fields, std::size_t count, std::string& error)
{
    if (fields.size() == count)
    {
        return true;
    }

    error = "expected " + std::to_string(count) + " fields, got " + std::to_string(fields.size());
    return false;
}

void write_row(std::ostream& out, std::initializer_list<std::string> fields)
{
    bool first = true;
    for (auto const& field : fields)
    {
        if (!first)
        {
            out << '\t';
        }
        first = false;
        out << escape_field(field);
    }
    out << '\n';
}

void write_list(std::ostream& out, std::string const& tag, std::vector<std::string> const& values)
{
    for (auto const& value : values)
    {
        write_row(out, {tag, value});
    }
}

bool parse_info(std::vector<std::string> const& fields, ServiceDetails& details, std::string& error)
{
    if (!require_fields(fields, 16, error))
    {
        return false;
    }

    details.name = fields[1];
    details.scope = fields[2];
    details.description = fields[3];
    details.load_state = fields[4];
    details.active_state = fields[5];
    details.sub_state = fields[6];
    details.unit_file_state = fields[7];
    details.fragment_path = fields[8];
    details.main_pid = fields[9];
    details.exec_main_status = fields[10];
    details.memory_current = fields[11];
    details.cpu_usage_nsec = fields[12];
    details.invocation_id = fields[13];
    details.source_path = fields[14];
    details.drop_in_paths = fields[15];
    return true;
}

bool append_one(std::vector<std::string> const& fields, std::vector<std::string>& values, std::string& error)
{
    if (!require_fields(fields, 2, error))
    {
        return false;
    }

    values.push_back(fields[1]);
    return true;
}

bool parse_row(std::vector<std::string> const& fields, ServiceDetails& details, std::string& error)
{
    if (fields.empty())
    {
        return true;
    }

    if (fields[0] == "INFO")
    {
        return parse_info(fields, details, error);
    }
    if (fields[0] == "WANT")
    {
        return append_one(fields, details.wants, error);
    }
    if (fields[0] == "REQUIRE")
    {
        return append_one(fields, details.requires_units, error);
    }
    if (fields[0] == "AFTER")
    {
        return append_one(fields, details.after, error);
    }
    if (fields[0] == "BEFORE")
    {
        return append_one(fields, details.before, error);
    }
    if (fields[0] == "STATUS")
    {
        return append_one(fields, details.status_lines, error);
    }
    if (fields[0] == "JOURNAL")
    {
        return append_one(fields, details.journal_lines, error);
    }
    if (fields[0] == "UNIT_FILE")
    {
        return append_one(fields, details.unit_file_lines, error);
    }

    error = "unknown service details wire row: " + fields[0];
    return false;
}

} // namespace

void write_service_details_wire(ServiceDetails const& details, std::ostream& out)
{
    out << wire_header << '\n';
    write_row(out,
              {"INFO",
               details.name,
               details.scope,
               details.description,
               details.load_state,
               details.active_state,
               details.sub_state,
               details.unit_file_state,
               details.fragment_path,
               details.main_pid,
               details.exec_main_status,
               details.memory_current,
               details.cpu_usage_nsec,
               details.invocation_id,
               details.source_path,
               details.drop_in_paths});

    write_list(out, "WANT", details.wants);
    write_list(out, "REQUIRE", details.requires_units);
    write_list(out, "AFTER", details.after);
    write_list(out, "BEFORE", details.before);
    write_list(out, "STATUS", details.status_lines);
    write_list(out, "JOURNAL", details.journal_lines);
    write_list(out, "UNIT_FILE", details.unit_file_lines);
}

std::string service_details_wire_text(ServiceDetails const& details)
{
    std::ostringstream out;
    write_service_details_wire(details, out);
    return out.str();
}

std::optional<ServiceDetails> parse_service_details_wire(std::string_view input, std::string& error)
{
    std::istringstream stream{std::string(input)};
    std::string line;
    if (!std::getline(stream, line))
    {
        error = "empty service details wire payload";
        return std::nullopt;
    }

    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }
    if (line != wire_header)
    {
        error = "invalid service details wire header";
        return std::nullopt;
    }

    ServiceDetails details;
    while (std::getline(stream, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }

        auto fields = split_tabs(line);
        if (!parse_row(fields, details, error))
        {
            return std::nullopt;
        }
    }

    return details;
}

} // namespace lt
