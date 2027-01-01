// Finds a newer version of the mod and puts it in place of this one. Only in builds that know where releases are published (CBF_UPDATE_REPO,
// set by package.sh): a server owner who builds the mod with another address must not get it replaced by a version with ours.
//
// Every release has a file update.txt: version, a short note, and for each system the name, SHA-256 and size of the new mod file. Its last
// line is an Ed25519 signature of everything above it. The mod only accepts what was signed with the key that belongs to this one, so
// someone who gets into the release page alone can not send code to players.
#pragma once
#include "plat.h"
#include <string>
namespace update {
constexpr const char* PUBLIC_KEY = "13f3ca7b85bc036222d166c91e3b9e6221b424be2b8ffde28f1bf42fdf844f76";
struct Info { std::string version, notes, file, sha256; size_t size = 0; };    // file is empty when this system needs the installer
bool newer(const std::string& a, const std::string& b);                         // is version a newer than b
bool read(const std::string& text, const std::string& system, Info& out, const char* key = PUBLIC_KEY);   // false: not signed by us, or not understood
}
