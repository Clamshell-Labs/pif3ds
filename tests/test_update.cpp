#include <string>

#include "test.h"
#include "update/manifest.h"
#include "update/sha256.h"

using namespace pif::update;

PIF_TEST(sha256_known_vectors) {
  PIF_EXPECT_EQ(sha256_hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", true);
  PIF_EXPECT_EQ(sha256_hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", true);
  const std::string two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  PIF_EXPECT_EQ(sha256_hex(two.data(), two.size()) ==
                    "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
                true);
  // Fed in odd pieces, a million 'a's.
  Sha256 s;
  const std::string chunk(997, 'a');
  size_t left = 1000000;
  while (left > 0) {
    const size_t n = left < chunk.size() ? left : chunk.size();
    s.add(chunk.data(), n);
    left -= n;
  }
  PIF_EXPECT_EQ(s.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", true);
}

PIF_TEST(update_version_parse_and_order) {
  Version v;
  PIF_EXPECT_EQ(parse_version("v1.4.0", &v), true);
  PIF_EXPECT_EQ(v.build(), 10400);
  PIF_EXPECT_EQ(v.str() == "1.4.0", true);
  PIF_EXPECT_EQ(parse_version("0.10.15", &v), true);
  PIF_EXPECT_EQ(v.build() > 904, true);  // 0.10.15 after 0.9.4
  PIF_EXPECT_EQ(parse_version("1.4", &v), false);
  PIF_EXPECT_EQ(parse_version("1.4.16", &v), false);  // micro has 4 bits in the CIA title version
  PIF_EXPECT_EQ(parse_version("1.64.0", &v), false);
  PIF_EXPECT_EQ(parse_version("1.4.0-rc", &v), false);
}

PIF_TEST(update_manifest_parse) {
  const std::string sha = "AB" + std::string(62, '0');
  const std::string json = "{ \"version\": \"1.4.0\", \"min_data_format\": 2, \"extra\": [1, {\"a\": null}, true],\n"
                           "  \"cia\": { \"name\": \"pif3ds.cia\", \"size\": 712345, \"sha256\": \"" + sha + "\" },\n"
                           "  \"notes\": \"Route 3,\\n\\\"faster\\\" setup \\u00e9\" }";
  Manifest m;
  std::string err;
  PIF_EXPECT_EQ(parse_manifest(json, &m, &err), true);
  PIF_EXPECT_EQ(m.version.build(), 10400);
  PIF_EXPECT_EQ(m.min_data_format, 2);
  PIF_EXPECT_EQ(m.cia_name == "pif3ds.cia", true);
  PIF_EXPECT_EQ(m.cia_size, 712345u);
  PIF_EXPECT_EQ(m.cia_sha256 == "ab" + std::string(62, '0'), true);
  PIF_EXPECT_EQ(m.notes == "Route 3,\n\"faster\" setup \xC3\xA9", true);
  PIF_EXPECT_EQ(download_url(m) == "https://github.com/clamshell-labs/pif3ds/releases/download/v1.4.0/pif3ds.cia", true);

  PIF_EXPECT_EQ(parse_manifest("{\"version\": \"1.4.0\"}", &m, &err), false);
  PIF_EXPECT_EQ(parse_manifest("{\"version\": \"1.4.0\", \"cia\": {\"name\": \"../x\", \"size\": 1, \"sha256\": \"" + sha +
                                   "\"}}",
                               &m, &err),
                false);
  PIF_EXPECT_EQ(parse_manifest("{\"version\": \"1.4.0\",", &m, &err), false);
  PIF_EXPECT_EQ(parse_manifest("<html>", &m, &err), false);
}
