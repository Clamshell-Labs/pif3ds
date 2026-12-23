#include "convert/job.h"

#include <algorithm>
#include <cstdio>

#include "convert/audio_export.h"
#include "convert/data_export.h"
#include "convert/battle_export.h"
#include "convert/dex_export.h"
#include "convert/font_export.h"
#include "convert/fs.h"
#include "convert/game.h"
#include "convert/game_data.h"
#include "convert/limits.h"
#include "convert/map_export.h"
#include "convert/pack_writer.h"
#include "convert/sprite_export.h"
#include "convert/wear_export.h"

namespace pif::convert {

const std::vector<int> kStoryMaps = {295, 160, 157, 139, 186, 48, 67, 68, 69, 70, 71, 73, 43,
                                       42,  77,  78,  79,  81,  371, 83, 84, 171, 86, 90, 92, 222,
                                       88,  89,  491, 380, 91,  93,  392, 381, 385, 386, 357,
    // Pewter to Cerulean, Nugget Bridge and Bill's cape
    459, 460, 379, 490, 96, 102, 103, 104, 105, 106, 494, 496, 515, 767, 801, 802,
    1, 4, 5, 7, 80, 383, 387, 388, 389, 461, 462, 8, 9, 10, 11, 384,
    // Route 5 to Vermilion, the underground path, the S.S. Anne and Lt. Surge
    12, 13, 214, 14, 15, 16, 396, 397, 410, 411, 425, 19, 20, 22, 23, 24, 25, 26,
    37, 61, 394, 395, 463, 27, 17, 28, 29, 30, 31, 34, 35, 36, 201,
    // Route 11, Diglett's Cave, Routes 9 and 10, Rock Tunnel, Lavender Town, Route 8
    399, 140, 398, 155, 158, 256, 464, 495, 351, 154, 349, 350, 512, 800, 391,
    50, 419, 420, 416, 417, 421, 418, 400, 401, 109, 409, 412,
    // Team Rocket in Cerulean, Route 7, Celadon City and the hideout
    6, 413, 95, 393, 447, 448, 510, 431, 453, 454, 768, 406, 407, 408, 451, 771, 62, 63, 64, 446,
    498, 500, 501, 502, 503, 504, 405, 432, 433, 434, 435, 436, 514, 542, 465, 466, 505, 506, 507,
    508, 509, 372, 72, 449, 45, 455, 456, 457,
    // Pokémon Tower, Routes 12 to 18, Fuchsia City and the Safari Zone
    402, 403, 467, 468, 469, 556, 142, 159, 471, 437, 440, 444, 713, 712, 714, 483,
    213, 438, 439, 474, 475, 146, 518, 517, 204, 193, 472, 477, 478, 479, 87, 481,
    482, 476, 492, 473, 804, 445, 484, 485, 486, 487, 488, 74, 75, 82, 107, 717,
    655,
    // Saffron City and Silph Co.
    108, 121, 212, 660, 661, 662, 663, 758, 665, 666, 667, 668, 757, 807, 122, 133, 151, 153, 156,
    179, 180, 182, 183, 184, 191, 112, 113, 114, 115, 195, 825, 829, 192, 152, 196, 199, 200, 415, 66,
    18, 232, 110, 111, 701, 772, 141, 194, 803,
    // Routes 19 to 21, Seafoam Islands, Cinnabar, the Power Plant and Mt. Ember
    57, 58, 59, 808, 53, 54, 55, 98, 125, 130, 135, 136, 189, 190, 206, 207, 208, 209,
    221, 703, 721, 616, 761, 173, 174, 181, 187, 56, 144, 197, 198, 762, 559, 561, 752, 753,
    754, 755, 756, 774,
    // Viridian Gym, Victory Road and the Pokémon League
    85, 148, 143, 40, 669, 145, 259, 260, 303, 304, 306, 307, 314, 315, 316, 317,
    318, 328, 341, 751,
    // The Sevii Islands
    722, 723, 724, 526, 527, 532, 533, 765, 773, 731, 732, 562, 568, 598, 612, 624, 766, 707, 563, 565, 567, 599, 626, 627,
    628, 629, 654, 564, 610, 806, 566, 630, 594, 600, 619, 620, 528, 826, 603, 604, 605, 617, 618, 625, 643,
    621, 622, 623, 569, 570, 608, 607, 361, 362, 720, 596, 597, 633, 634, 639, 640, 641, 642,
    227, 228, 480, 560, 588, 606, 609, 679, 680, 681, 682, 683, 684, 685, 686, 687, 688, 689,
    690, 691, 810, 811, 812, 813, 814, 815,
    // Johto: Goldenrod City, its roads and Pinkan Island
    237, 41, 265, 249, 250, 239, 524, 251, 241, 299, 255, 242, 292, 243, 309, 246, 248, 716,
    308, 276, 129, 240, 298, 254, 297, 293, 244, 247, 266, 302, 294, 296, 51, 46, 428, 531,
    // Johto: the National Park, Violet City, Azalea Town, Cherrygrove City, New Bark Town and around
    277, 278, 338, 284, 283, 279, 281, 337, 282, 340, 339, 285, 286, 288, 342, 287, 230, 289, 343, 344,
    347, 352, 348, 354, 353, 345, 519, 267, 268, 272, 269, 263, 273, 270, 360, 264, 363, 677, 235, 346,
    586, 301, 522, 261, 274, 590, 300, 536, 262, 364, 589, 537, 310, 320, 540, 319, 591, 538, 311, 370,
    366, 545, 367, 368, 539, 137, 313, 147, 520, 521, 325, 326, 312, 321, 258, 327,
    // Johto: Ecruteak City, Mahogany Town, Blackthorn City and around; Mt. Silver; Cerulean Cave
    587, 359, 331, 670, 334, 335, 330, 377, 329, 797, 676, 673, 671, 582, 675, 674, 672, 585, 832, 584, 583,
    611, 575, 579, 581, 648, 577, 332, 692, 693, 336, 426, 649, 697, 696, 576, 580, 631, 698, 694, 653, 704,
    47, 49, 632, 644, 636, 647, 376, 652, 635, 650, 638, 637, 651, 645, 646, 529, 530, 776, 777, 778, 779,
    780, 781, 782, 783, 784, 322, 323, 324, 544, 798, 827, 828, 830, 819, 821, 822, 823, 824, 167, 65, 168,
    169, 170, 176, 177, 523, 805, 178, 423, 458, 511, 513, 744,
    // The Battle Factory, the Battle Tower and the Prize Exchange
    734, 735, 736, 737, 786, 787, 789,
    // The art gallery
    788, 358,
    // The Secret Garden
    185};

namespace {
bool read_file(const std::string& path, std::vector<uint8_t>* out) {
  std::FILE* f = fs::open(path, "rb");
  if (!f) return false;
  uint8_t b[16384];
  size_t n;
  while ((n = std::fread(b, 1, sizeof b, f)) > 0) out->insert(out->end(), b, b + n);
  std::fclose(f);
  return true;
}

bool write_packs(const PackWriter& w, const std::string& path, std::string* error) {
  if (w.write(path)) return true;
  *error = "could not write " + path + " (is the SD card full?)";
  return false;
}
// What mons.pak was made from: line 1 the sprite code and game files, line 2
// the pack's size, line 3 the species.
std::string sprite_source(const GameFiles& files) {
  const GameVersion v = read_game_version(files);
  std::string s = "sprites " + std::to_string(kSpriteVersion) + " game " + v.game + " data " + v.data_file;
  std::vector<uint8_t> buf;
  for (const char* f : {"Data/species.dat", "Data/sprites/CUSTOM_SPRITES", "Data/sprites/Sprite_Credits.csv",
                        "Data/sprites/Sprite Credits.csv"}) {
    buf.clear();
    files.read(f, buf);
    s += " " + std::to_string(buf.size());
  }
  std::replace(s.begin(), s.end(), '\n', ' ');
  return s;
}

std::string species_line(const std::vector<int>& scope) {
  std::string s;
  for (int id : scope) s += std::to_string(id) + " ";
  return s + "+ alternates";  // since D-101
}

long file_size(const std::string& path) {
  std::FILE* f = fs::open(path, "rb");
  if (!f) return -1;
  const long n = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1;
  std::fclose(f);
  return n;
}

}  // namespace

std::string ConvertJob::fingerprint(const GameFiles& files) {
  const GameVersion v = read_game_version(files);
  std::string s = "converter " + std::to_string(kConverterVersion) + "\ngame " + v.game + "\ndata " + v.data_file + "\n";
  std::vector<uint8_t> buf;
  for (const char* f : {"Data/species.dat", "Data/MapInfos.rxdata", "Data/trainers.dat", "Data/sprites/CUSTOM_SPRITES"}) {
    buf.clear();
    files.read(f, buf);
    s += std::string(f) + " " + std::to_string(buf.size()) + "\n";
  }
  return s;
}

bool ConvertJob::up_to_date(const GameFiles& files, const std::string& out_dir) {
  std::vector<uint8_t> stamp;
  if (!read_file(stamp_path(out_dir), &stamp)) return false;
  return std::string(stamp.begin(), stamp.end()) == fingerprint(files);
}

bool ConvertJob::step(const std::string& name) {
  if (progress && !progress(name, done_, total_)) {
    error_ = "cancelled";
    return false;
  }
  return true;
}

bool ConvertJob::run() {
  Game game(files_);
  if (!game.open()) {
    error_ = game.error();
    return false;
  }
  // A stale stamp must not survive a half-finished run.
  fs::remove(stamp_path(opt_.out_dir));
  const std::string out = opt_.out_dir;
  if (opt_.story.empty()) opt_.story = opt_.maps.empty() ? kStoryMaps : opt_.maps;
  if (opt_.maps.empty()) {
    const Marshal* infos = game.load("MapInfos.rxdata");
    if (!infos) {
      error_ = game.error();
      return false;
    }
    for (const auto& kv : infos->root().pairs) {
      const int64_t id = to_i(infos->at(kv.first));
      if (id > 0 && id <= kMaxMapId) opt_.maps.push_back(static_cast<int>(id));
    }
    std::sort(opt_.maps.begin(), opt_.maps.end());
    opt_.maps.erase(std::unique(opt_.maps.begin(), opt_.maps.end()), opt_.maps.end());
  }
  // Maps that share a tileset together (Game::tileset_sheet keeps one).
  if (!step("Looking at the maps")) return false;
  std::vector<int> order = opt_.maps;
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return game.map_tileset(a) < game.map_tileset(b); });
  int skipped = 0;
  total_ = static_cast<int>(opt_.maps.size()) + 4 + (opt_.ui ? 1 : 0) + (opt_.audio ? 1 : 0);
  done_ = 0;
  Coverage cov;
  AudioRefs audio;
  std::vector<int64_t> common;
  for (int id : order) {
    if (!step("Map " + std::to_string(id))) return false;
    const bool story = std::find(opt_.story.begin(), opt_.story.end(), id) != opt_.story.end();
    MapExport m(game, id, cov, story ? &audio : nullptr);
    std::vector<Record> recs;
    if (!m.build(&recs)) {
      // The game ships a few unused, broken maps: only the story's must work.
      if (story) {
        error_ = m.error();
        return false;
      }
      say("skipped " + m.error());
      ++skipped;
      done_++;
      continue;
    }
    for (int64_t c : m.common_events())
      if (std::find(common.begin(), common.end(), c) == common.end()) common.push_back(c);
    PackWriter w(2);
    for (Record& r : recs) w.add(r.fourcc.c_str(), std::move(r.data));
    char name[32];
    std::snprintf(name, sizeof name, "/map_%03d.pak", id);
    if (!w.write_compressed(out + name)) {
      error_ = "could not write " + out + name + " (is the SD card full?)";
      return false;
    }
    done_++;
  }
  if (!step("Pokemon, items and trainers")) return false;
  // What later steps need from the game data; the rest is freed before audio and sprites (3DS memory).
  std::vector<int> scope;
  std::vector<std::string> types;
  std::vector<std::pair<int, std::string>> species_syms;
  {
  DataExport data(game, opt_.story, opt_.species);
  data.set_encounter_maps(opt_.maps);
  data.audio = &audio;
  std::vector<uint8_t> logo_png;
  if (!opt_.logo.empty() && !read_file(opt_.logo, &logo_png)) {
    error_ = "cannot read logo " + opt_.logo;
    return false;
  }
  {
    std::vector<Record> recs;
    if (!data.build(&recs, common, logo_png)) {
      error_ = "data: " + data.error();
      return false;
    }
    PackWriter w(1);
    for (Record& r : recs) w.add(r.fourcc.c_str(), std::move(r.data));
    if (!write_packs(w, out + "/data.pak", &error_)) return false;
  }
  done_++;
  say("maps + data.pak: " + std::to_string(static_cast<int>(opt_.maps.size()) - skipped) + " maps, " + std::to_string(data.mons().scope().size()) +
      " species, scripts " + std::to_string(cov.scripts_ok + data.coverage.scripts_ok) + "/" +
      std::to_string(cov.scripts_ok + cov.scripts_failed + data.coverage.scripts_ok + data.coverage.scripts_failed) +
      " translated");
  scope = data.mons().scope();
  for (const auto& k : data.mons().trainer_keys())
    if (std::find(types.begin(), types.end(), k.type) == types.end()) types.push_back(k.type);
  for (int id : scope) {
    const std::string sym = data.mons().species_symbol(id);
    if (!sym.empty()) species_syms.push_back({id, sym});
  }
  }
  {
    if (!step("Pokedex entries")) return false;
    PackWriter w(7);
    int entries = 0;
    if (!dex_pack(game, scope, &w, &entries)) {
      error_ = "could not read the Pokedex entries";
      return false;
    }
    if (!write_packs(w, out + "/dex.pak", &error_)) return false;
    say("dex.pak: " + std::to_string(entries) + " entries for fusions");
    done_++;
  }
  {
    if (!step("Battle backgrounds and moves")) return false;
    game.release_caches();
    PackWriter w(8);
    BattleArtReport r;
    if (!battle_pack(game, &w, &r)) {
      error_ = "could not read the battle animations";
      return false;
    }
    if (!write_packs(w, out + "/battle.pak", &error_)) return false;
    say("battle.pak: " + std::to_string(r.animations) + " animations, " + std::to_string(r.sheets) + " sheets, " +
        std::to_string(r.pictures) + " pictures");
    done_++;
  }
  game.release_caches();
  {
    if (!step("Clothes, hats and hair")) return false;
    PackWriter w(6);
    if (!wear_pack(game, &w)) {
      error_ = "could not read the clothes, hats and hair";
      return false;
    }
    if (!write_packs(w, out + "/wear.pak", &error_)) return false;
    done_++;
  }
  if (opt_.ui) {
    if (!step("Font")) return false;
    FontExport fe(game);
    std::vector<Record> recs;
    if (fe.build(&recs)) {
      PackWriter w(5);
      for (Record& r : recs) w.add(r.fourcc.c_str(), std::move(r.data));
      if (!write_packs(w, out + "/ui.pak", &error_)) return false;
      say("ui.pak: " + std::to_string(recs.size()) + " fonts");
    } else {
      say("ui.pak skipped: Fonts/power green*.ttf missing");
    }
    done_++;
  }
  if (opt_.audio) {
    if (!step("Music and sounds")) return false;
    AudioExport ae(game, opt_.story, types, species_syms, audio);
    PackWriter w(4);
    ae.build(&w);
    if (!write_packs(w, out + "/audio.pak", &error_)) return false;
    say("audio.pak: " + std::to_string(ae.report.tracks) + " sounds, " + std::to_string(ae.report.missing.size()) +
        " missing");
    done_++;
  }
  if (opt_.sprites) {
    const std::string pack = out + "/mons.pak", sprite_stamp = out + "/sprites.stamp";
    const std::string source = sprite_source(files_), species = species_line(scope);
    std::vector<uint8_t> raw;
    bool same_source = false, same_species = false;
    if (opt_.reuse_sprites && read_file(sprite_stamp, &raw)) {
      const std::string old(raw.begin(), raw.end());
      const std::string head = source + "\n" + std::to_string(file_size(pack)) + "\n";
      same_source = old.compare(0, head.size(), head) == 0;
      same_species = same_source && old.substr(head.size()) == species + "\n";
    }
    if (same_species) {
      say("mons.pak: unchanged, kept");
      total_ = ++done_;
    } else {
      SpriteExport sp(game, scope);
      if (same_source) sp.previous = pack;
      const int base_done = done_;
      total_ += static_cast<int>(scope.size());
      sp.progress = [&](int head, int heads) {
        done_ = base_done + head;
        (void)heads;
        return step("Battle sprites");
      };
      PackWriter w(3);
      const std::string scratch = out + "/mons.scratch", journal = out + "/mons.journal";
      if (opt_.resume) sp.journal = journal, sp.source = source + "\n" + species + "\n";
      if (!sp.build(&w, scratch)) {
        if (error_.empty()) error_ = "could not write " + scratch + " (is the SD card full?)";
        sp.close_files();
        if (!opt_.resume) fs::remove(scratch);
        return false;
      }
      fs::remove(sprite_stamp);  // only now does the old pack go
      const bool packed = write_packs(w, pack, &error_);
      sp.close_files();  // Windows doesn't delete a file that is open
      fs::remove(scratch);
      if (opt_.resume) fs::remove(journal);
      if (!packed) return false;
      const std::string text = source + "\n" + std::to_string(file_size(pack)) + "\n" + species + "\n";
      std::FILE* sf = fs::open(sprite_stamp, "wb");
      const bool wrote = sf && std::fwrite(text.data(), 1, text.size(), sf) == text.size();
      if (sf) std::fclose(sf);
      if (!wrote) fs::remove(sprite_stamp);  // the next conversion makes them all again
      say("mons.pak: " + std::to_string(sp.report.sprites) + " sprites (" + std::to_string(sp.report.alternates) +
          " alternates, " + std::to_string(sp.report.reused) + " kept" +
          (sp.report.resumed ? ", went on after " + std::to_string(sp.report.resumed) + " Pokemon" : std::string()) + "), " + std::to_string(sp.report.artists) + " artists");
      done_ = total_;
    }
  }
  const std::string stamp = fingerprint(files_);
  const std::string tmp = stamp_path(out) + ".tmp";
  std::FILE* f = fs::open(tmp, "wb");
  const bool ok = f && std::fwrite(stamp.data(), 1, stamp.size(), f) == stamp.size();
  if (f) std::fclose(f);
  if (!ok || !fs::rename(tmp, stamp_path(out))) {
    error_ = "could not write " + stamp_path(out);
    return false;
  }
  step("Done");
  return true;
}

}  // namespace pif::convert
