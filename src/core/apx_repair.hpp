#pragma once
#include <filesystem>
#include <string>

// Recovery attempted after a failed native load
bool backupAPXFile(std::filesystem::path const& path, std::filesystem::path& backup, std::string& error);
bool repairAPXFile(std::filesystem::path const& path, std::string& detail);
