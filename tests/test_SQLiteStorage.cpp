#include "../include/SQLiteStorage.h"

#include <gtest/gtest.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>

class SQLiteStorageTest : public ::testing::Test {
protected:
    const std::string TEST_DB = "test_storage.db";
    SQLiteStorage storage;

    static void removeDbFiles(const std::string& dbPath) {
        std::remove(dbPath.c_str());
        std::remove((dbPath + "-wal").c_str());
        std::remove((dbPath + "-shm").c_str());
    }

    void SetUp() override {
        removeDbFiles(TEST_DB);
        ASSERT_TRUE(storage.open(TEST_DB));
    }

    void TearDown() override {
        storage.close();
        removeDbFiles(TEST_DB);
    }
};

TEST_F(SQLiteStorageTest, OpenAndClose) {
    EXPECT_TRUE(storage.isOpen());
    storage.close();
    EXPECT_FALSE(storage.isOpen());
}

TEST_F(SQLiteStorageTest, OpenInvalidPath) {
    SQLiteStorage bad;
    EXPECT_FALSE(bad.open(TEST_DB + "/nested/test.db"));
    EXPECT_FALSE(bad.isOpen());
    EXPECT_FALSE(bad.getLastError().empty());
}

TEST_F(SQLiteStorageTest, CreateTableAndInsert) {
    EXPECT_TRUE(storage.execute(
        "CREATE TABLE devices ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name TEXT NOT NULL,"
        "  type TEXT NOT NULL,"
        "  status TEXT DEFAULT 'off'"
        ");"
    ));

    EXPECT_TRUE(storage.execute(
        "INSERT INTO devices (name, type, status) VALUES (?, ?, ?);",
        {"Lamp1", "lamp", "on"}
    ));

    EXPECT_TRUE(storage.execute(
        "INSERT INTO devices (name, type, status) VALUES (?, ?, ?);",
        {"Radiator1", "radiator", "off"}
    ));
}

TEST_F(SQLiteStorageTest, QueryAll) {
    storage.execute(
        "CREATE TABLE devices (id INTEGER PRIMARY KEY, name TEXT, type TEXT);"
    );
    storage.execute("INSERT INTO devices (name, type) VALUES (?, ?);", {"Lamp1", "lamp"});
    storage.execute("INSERT INTO devices (name, type) VALUES (?, ?);", {"Plug1", "plug"});

    auto rows = storage.query("SELECT * FROM devices;");
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0]["name"], "Lamp1");
    EXPECT_EQ(rows[1]["name"], "Plug1");
}

TEST_F(SQLiteStorageTest, ParameterizedQuery) {
    storage.execute(
        "CREATE TABLE devices (id INTEGER PRIMARY KEY, name TEXT, type TEXT);"
    );
    storage.execute("INSERT INTO devices (name, type) VALUES (?, ?);", {"Lamp1", "lamp"});
    storage.execute("INSERT INTO devices (name, type) VALUES (?, ?);", {"Plug1", "plug"});

    auto rows = storage.query("SELECT * FROM devices WHERE type = ?;", {"lamp"});
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0]["name"], "Lamp1");
}

TEST_F(SQLiteStorageTest, UpdateAndDelete) {
    storage.execute("CREATE TABLE devices (id INTEGER PRIMARY KEY, name TEXT, status TEXT);");
    storage.execute("INSERT INTO devices (name, status) VALUES (?, ?);", {"Lamp1", "on"});

    EXPECT_TRUE(storage.execute("UPDATE devices SET status = ? WHERE name = ?;", {"off", "Lamp1"}));

    auto rows = storage.query("SELECT status FROM devices WHERE name = ?;", {"Lamp1"});
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0]["status"], "off");

    EXPECT_TRUE(storage.execute("DELETE FROM devices WHERE name = ?;", {"Lamp1"}));
    rows = storage.query("SELECT * FROM devices;");
    EXPECT_TRUE(rows.empty());
}

TEST_F(SQLiteStorageTest, TransactionCommit) {
    storage.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, val TEXT);");

    EXPECT_TRUE(storage.beginTransaction());
    storage.execute("INSERT INTO t (val) VALUES (?);", {"a"});
    storage.execute("INSERT INTO t (val) VALUES (?);", {"b"});
    EXPECT_TRUE(storage.commitTransaction());

    auto rows = storage.query("SELECT * FROM t;");
    EXPECT_EQ(rows.size(), 2u);
}

TEST_F(SQLiteStorageTest, TransactionRollback) {
    storage.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, val TEXT);");
    storage.execute("INSERT INTO t (val) VALUES (?);", {"keeper"});

    EXPECT_TRUE(storage.beginTransaction());
    storage.execute("INSERT INTO t (val) VALUES (?);", {"ghost"});
    EXPECT_TRUE(storage.rollbackTransaction());

    auto rows = storage.query("SELECT * FROM t;");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0]["val"], "keeper");
}

TEST_F(SQLiteStorageTest, MoveConstructor) {
    SQLiteStorage moved = std::move(storage);
    EXPECT_TRUE(moved.isOpen());
    EXPECT_FALSE(storage.isOpen());

    auto rows = moved.query("SELECT 1 AS val;");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0]["val"], "1");
}

TEST_F(SQLiteStorageTest, ExecuteWithoutOpen) {
    SQLiteStorage closed;
    EXPECT_FALSE(closed.execute("SELECT 1;"));
}

TEST_F(SQLiteStorageTest, InvalidSQL) {
    EXPECT_FALSE(storage.execute("INVALID SQL;"));
    EXPECT_FALSE(storage.getLastError().empty());
}

TEST_F(SQLiteStorageTest, AutoCreatesMissingParentDirectories) {
    const std::filesystem::path tempRoot = "tmp_sqlite_auto_dir";
    const std::filesystem::path dbPath = tempRoot / "nested" / "smart_home.db";
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    ASSERT_FALSE(std::filesystem::exists(tempRoot));

    SQLiteStorage autoStorage;
    ASSERT_TRUE(autoStorage.open(dbPath.string()));
    EXPECT_TRUE(autoStorage.isOpen());
    EXPECT_TRUE(std::filesystem::exists(dbPath));

    EXPECT_TRUE(autoStorage.execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT);"));
    EXPECT_TRUE(autoStorage.execute("INSERT INTO items (name) VALUES (?);", {"Lamp1"}));
    auto rows = autoStorage.query("SELECT name FROM items;");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0]["name"], "Lamp1");

    autoStorage.close();
    std::filesystem::remove_all(tempRoot, ec);
}

TEST_F(SQLiteStorageTest, InMemoryDatabaseSetsBusyTimeout) {
    SQLiteStorage memStorage;
    ASSERT_TRUE(memStorage.open(":memory:"));
    EXPECT_TRUE(memStorage.isOpen());

    auto rows = memStorage.query("PRAGMA busy_timeout;");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0]["timeout"], "5000");
}

TEST_F(SQLiteStorageTest, SetsBusyTimeoutAndWalMode) {
    auto timeoutRows = storage.query("PRAGMA busy_timeout;");
    ASSERT_EQ(timeoutRows.size(), 1u);
    EXPECT_EQ(timeoutRows[0]["timeout"], "5000");

    auto walRows = storage.query("PRAGMA journal_mode;");
    ASSERT_EQ(walRows.size(), 1u);
    EXPECT_EQ(walRows[0]["journal_mode"], "wal");
}

TEST_F(SQLiteStorageTest, ConcurrentWriteWaitsWithBusyTimeout) {
    ASSERT_TRUE(storage.execute("CREATE TABLE concurrent_t (id INTEGER PRIMARY KEY AUTOINCREMENT, val TEXT);"));

    SQLiteStorage writer2;
    ASSERT_TRUE(writer2.open(TEST_DB));

    ASSERT_TRUE(storage.execute("BEGIN IMMEDIATE;"));

    bool writer2Success = false;
    std::string writer2Error;
    std::thread worker([&]() {
        writer2Success = writer2.execute("INSERT INTO concurrent_t (val) VALUES (?);", {"from_writer2"});
        if (!writer2Success) {
            writer2Error = writer2.getLastError();
        }
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    ASSERT_TRUE(storage.commitTransaction());

    worker.join();
    writer2.close();

    EXPECT_TRUE(writer2Success) << writer2Error;
    auto rows = storage.query("SELECT val FROM concurrent_t;");
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0]["val"], "from_writer2");
}
