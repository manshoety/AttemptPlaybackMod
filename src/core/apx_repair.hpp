#pragma once
#include <filesystem>
#include <cstddef>
#include <string>

// Recovery attempted after a failed native load
bool backupAPXFile(std::filesystem::path const& path, std::filesystem::path& backup, std::string& error);
bool repairAPXFile(std::filesystem::path const& path, std::string& detail);

// Called before first catalog published for an attached level
// Returns completed backup transactions (including already merged duplicates)
std::size_t recoverAPXBackups(std::filesystem::path const& path);
