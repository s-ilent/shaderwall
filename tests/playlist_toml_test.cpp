#include "playlist_toml.h"
#include <cassert>
#include <iostream>
using namespace swplaylist;
using namespace std::chrono_literals;
int main() {
    const auto parse = [](const std::string& text) { auto t=swconfig::parse(text,65536); return read_playlist(swconfig::required(t,"playlist")); };
    const auto serialize = [](const Playlist& p) {toml::table t;t.insert("playlist",write_playlist(p));return swconfig::serialize(t,65536); };
    const auto minimal = "[[playlist.items]]\nid='one'\nwallpaper='default'\n";
    auto single = parse(minimal);
    assert(single.items.size() == 1 && single.duration == 30min && single.order == Order::Sequential && !single.items[0].conditions.time);
    assert(same(single, parse(serialize(single))));
    const auto sample = R"toml([playlist]
order='shuffle'
duration_seconds=1800
[[playlist.items]]
id='day'
wallpaper='bundled:horizon'
from='07:00'
until='19:00'
[[playlist.items]]
id='night'
wallpaper='bundled:aurora'
preset='authored:Night'
from='19:00'
until='07:00'
days=['mon','tue','wed','thu','fri']
[[playlist.items]]
id='custom'
wallpaper='library:{abcd0000-0000-0000-0000-000000000001}'
preset='user:{ABCD0000-0000-0000-0000-000000000002}'
duration_seconds=60
[playlist.items.parameters]
gain=0.5
layout='Two-colour'
)toml";
    auto p = parse(sample);
    assert(p.items.size() == 3 && p.order == Order::Shuffle && p.items[2].duration == 60s);
    assert(matches(p.items[1].conditions, {5, 419}) && !matches(p.items[1].conditions, {5, 1140}));
    assert(same(p, parse(serialize(p))) && serialize(parse(serialize(p))) == serialize(p));
    auto rejects = [&](const std::string& text) {try{(void)parse(text);return false;}catch(const std::exception&){return true;} };
    for (auto suffix : {"from='01:00'\n", "from='24:00'\nuntil='01:00'\n", "from='1:00'\nuntil='02:00'\n", "from='00:60'\nuntil='02:00'\n", "from='01:00'\nuntil='01:00'\n", "days=[]\n", "days=['mon','mon']\n", "days=['monday']\n", "duration_seconds=0\n", "duration_seconds=1.5\n", "preset='user:Night'\n", "weight=2\n"}) assert(rejects(std::string(minimal) + suffix));
    assert(rejects("[playlist]\nitems=[]\n"));
    assert(rejects("[playlist]\norder='weighted'\n" + std::string(minimal)));
    assert(rejects(std::string(minimal) + minimal));
    std::cout << "Playlist TOML tests passed\n";
}
