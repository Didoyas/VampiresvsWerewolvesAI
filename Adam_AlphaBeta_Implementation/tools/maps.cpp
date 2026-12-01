// maps.cpp - see maps.h

#include "maps.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace {

// Value of the attribute `name="..."` inside `tag`, as an integer.
int attribute(const std::string& tag, const std::string& name, const std::string& file) {
    std::size_t pos = tag.find(" " + name + "=\"");
    if (pos == std::string::npos)
        throw std::runtime_error(file + ": attribute " + name + " missing in " + tag);
    pos += name.size() + 3;
    std::size_t end = tag.find('"', pos);
    try {
        return std::stoi(tag.substr(pos, end - pos));
    } catch (const std::exception&) {
        throw std::runtime_error(file + ": attribute " + name + " is not a number in " + tag);
    }
}

}  // namespace

State load_map(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open map " + path);
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();

    State s;
    bool have_map = false, have_vampires = false, have_werewolves = false;
    std::size_t pos = 0;
    while ((pos = text.find('<', pos)) != std::string::npos) {
        std::size_t end = text.find('>', pos);
        if (end == std::string::npos) break;
        const std::string tag = text.substr(pos, end - pos + 1);
        pos = end;
        if (tag.rfind("<Map ", 0) == 0) {
            s.width = attribute(tag, "Columns", path);
            s.height = attribute(tag, "Rows", path);
            have_map = true;
        } else if (tag.rfind("<Humans ", 0) == 0 || tag.rfind("<Vampires ", 0) == 0 ||
                   tag.rfind("<Werewolves ", 0) == 0) {
            int x = attribute(tag, "X", path), y = attribute(tag, "Y", path);
            int count = attribute(tag, "Count", path);
            if (!have_map || x < 0 || y < 0 || x >= s.width || y >= s.height || count < 1 ||
                s.find(x, y) != nullptr)
                throw std::runtime_error(path + ": invalid or duplicated cell in " + tag);
            if (tag[1] == 'H') s.set_cell(x, y, count, 0, 0);
            else if (tag[1] == 'V') { s.set_cell(x, y, 0, count, 0); have_vampires = true; }
            else { s.set_cell(x, y, 0, 0, count); have_werewolves = true; }
        }
    }
    if (!have_map || !have_vampires || !have_werewolves)
        throw std::runtime_error(path + ": <Map>, <Vampires> or <Werewolves> missing");
    return s;
}

std::vector<std::pair<std::string, State>> load_maps(const std::vector<std::string>& paths) {
    std::vector<std::string> files;
    for (const std::string& p : paths) {
        if (std::filesystem::is_directory(p)) {
            for (const auto& entry : std::filesystem::directory_iterator(p)) {
                if (entry.path().extension() == ".xml")
                    files.push_back(entry.path().string());
            }
        } else {
            files.push_back(p);
        }
    }
    // Natural order: map2 before map10 (shorter names first, then alphabetical).
    std::sort(files.begin(), files.end(), [](const std::string& x, const std::string& y) {
        return x.size() != y.size() ? x.size() < y.size() : x < y;
    });
    std::vector<std::pair<std::string, State>> maps;
    for (const std::string& f : files)
        maps.push_back({std::filesystem::path(f).stem().string(), load_map(f)});
    return maps;
}

bool is_symmetric(const State& s) {
    for (const Cell& c : s.cells) {
        const Cell* m = s.find(s.width - 1 - c.x, s.height - 1 - c.y);
        if (m == nullptr || m->humans != c.humans || m->us != c.them || m->them != c.us)
            return false;
    }
    return true;
}
