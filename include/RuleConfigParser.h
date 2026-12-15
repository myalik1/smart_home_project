#pragma once

#include "RuleEngine.h"
#include "RuleAction.h"
#include "json.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <memory>

class RuleConfigParser {
public:
    RuleConfigParser() = default;
    virtual ~RuleConfigParser() = default;

    // Loads and registers rules from a JSON file into RuleEngine
    bool loadFromFile(const std::string& filePath, RuleEngine& engine);

    // Loads and registers rules from a JSON string into RuleEngine
    bool loadFromString(const std::string& jsonContent, RuleEngine& engine);

    // Validates into a staging engine first, then atomically replaces engine timers on success
    bool reloadFromFile(const std::string& filePath, RuleEngine& engine);
    bool reloadFromString(const std::string& jsonContent, RuleEngine& engine);

    // Saves current engine rules into a formatted JSON file
    bool saveToFile(const std::string& filePath, const RuleEngine& engine) const;

    // Serializes rules from engine into JSON string
    std::string exportToJson(const RuleEngine& engine) const;

    std::string getLastError() const;
    size_t getLastLoadedCount() const;

private:
    std::string lastError_;
    size_t lastLoadedCount_ = 0;

    static bool parseTimeStr(const std::string& timeStr, int& outHour, int& outMinute, int& outSecond);
    static bool parseAction(const nlohmann::json& actionJson, RuleAction& outAction);
};

class RuleFileReloader {
public:
    enum class ReloadResult {
        UNCHANGED,
        RELOADED,
        CLEARED,
        ERROR
    };

    explicit RuleFileReloader(std::string filePath);

    bool loadInitial(RuleEngine& engine);
    ReloadResult checkAndReloadIfModified(RuleEngine& engine, bool force = false);

    const std::string& filePath() const { return filePath_; }
    const std::string& getLastError() const { return lastError_; }
    size_t getLastLoadedCount() const { return lastLoadedCount_; }
    bool hasTrackedFile() const { return hasFile_; }

private:
    std::string filePath_;
    std::string lastError_;
    size_t lastLoadedCount_ = 0;
    bool hasFile_ = false;
    std::filesystem::file_time_type lastWriteTime_{};
    std::uintmax_t lastFileSize_ = 0;
    bool hasFailedSnapshot_ = false;
    std::filesystem::file_time_type lastFailedWriteTime_{};
    std::uintmax_t lastFailedFileSize_ = 0;
    int failedRetryCount_ = 0;
};
