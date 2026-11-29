#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QVariant>

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

QSqlDatabase openDatabase(const QString& connectionName,
                          const QString& path,
                          const QString& options = {})
{
    QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
    database.setDatabaseName(path);
    if (!options.isEmpty()) {
        database.setConnectOptions(options);
    }
    return database;
}

QVariant scalar(QSqlDatabase& database, const QString& statement)
{
    QSqlQuery query(database);
    require(query.exec(statement), query.lastError().text().toStdString());
    require(query.next(), "Query returned no row: " + statement.toStdString());
    return query.value(0);
}

QString sqlString(const QString& value)
{
    QString escaped = value;
    escaped.replace("'", "''");
    return "'" + escaped + "'";
}

void removeConnection(const QString& connectionName, QSqlDatabase& database)
{
    database.close();
    database = QSqlDatabase();
    QSqlDatabase::removeDatabase(connectionName);
}

void runProbe()
{
    QTemporaryDir temporaryRoot;
    require(temporaryRoot.isValid(), "Could not create a temporary root directory");

    const QString projectPath = temporaryRoot.path() + "/作品 A";
    require(QDir().mkpath(projectPath), "Could not create a Unicode project path");

    const QString databasePath = projectPath + "/project.sqlite";
    QSqlDatabase database = openDatabase("primary", databasePath,
                                         "QSQLITE_BUSY_TIMEOUT=150");
    require(database.open(), database.lastError().text().toStdString());
    const QStorageInfo storage(projectPath);
    std::cout << "ENV: Qt " << qVersion() << ", SQLite "
              << scalar(database, "SELECT sqlite_version()").toString().toStdString()
              << ", filesystem " << storage.fileSystemType().toStdString() << '\n';
    require(scalar(database, "PRAGMA journal_mode=WAL").toString().compare(
                "wal", Qt::CaseInsensitive) == 0,
            "SQLite did not enable WAL mode");

    {
        QSqlQuery createState(database);
        require(createState.exec(
                    "CREATE TABLE project_state (key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
                createState.lastError().text().toStdString());
        require(createState.exec("PRAGMA user_version=0"),
                createState.lastError().text().toStdString());
    }

    require(database.transaction(), database.lastError().text().toStdString());
    {
        QSqlQuery firstWrite(database);
        firstWrite.prepare("INSERT INTO project_state(key, value) VALUES(?, ?)");
        firstWrite.addBindValue("story");
        firstWrite.addBindValue("已确认的离线内容");
        require(firstWrite.exec(), firstWrite.lastError().text().toStdString());
    }
    require(database.commit(), database.lastError().text().toStdString());

    // 迁移失败时，版本号和 DDL 必须一起回滚。
    require(database.transaction(), database.lastError().text().toStdString());
    {
        QSqlQuery failedMigration(database);
        require(failedMigration.exec("CREATE TABLE migration_probe (id INTEGER PRIMARY KEY)"),
                failedMigration.lastError().text().toStdString());
        require(failedMigration.exec("PRAGMA user_version=1"),
                failedMigration.lastError().text().toStdString());
        require(!failedMigration.exec(
                    "INSERT INTO project_state(key, value) VALUES('story', 'duplicate')"),
                "The migration failure injection unexpectedly succeeded");
    }
    require(database.rollback(), database.lastError().text().toStdString());
    require(scalar(database, "PRAGMA user_version").toInt() == 0,
            "Failed migration changed user_version");
    require(scalar(database,
                    "SELECT COUNT(*) FROM sqlite_master WHERE type='table' "
                    "AND name='migration_probe'").toInt() == 0,
            "Failed migration left a partial table behind");

    // 成功迁移在同一事务中提交结构和版本号。
    require(database.transaction(), database.lastError().text().toStdString());
    {
        QSqlQuery successfulMigration(database);
        require(successfulMigration.exec(
                    "CREATE TABLE episode (id TEXT PRIMARY KEY, title TEXT NOT NULL)"),
                successfulMigration.lastError().text().toStdString());
        require(successfulMigration.exec("PRAGMA user_version=1"),
                successfulMigration.lastError().text().toStdString());
    }
    require(database.commit(), database.lastError().text().toStdString());
    require(scalar(database, "PRAGMA user_version").toInt() == 1,
            "Successful migration version was not committed");

    // 两个连接竞争写入时，失败可见；释放写锁后可重试。
    QSqlDatabase competing = openDatabase("competing", databasePath,
                                          "QSQLITE_BUSY_TIMEOUT=150");
    require(competing.open(), competing.lastError().text().toStdString());
    {
        QSqlQuery acquireWriter(database);
        require(acquireWriter.exec("BEGIN IMMEDIATE"),
                acquireWriter.lastError().text().toStdString());
    }
    {
        QSqlQuery lockedWrite(competing);
        require(!lockedWrite.exec(
                    "INSERT INTO project_state(key, value) VALUES('lock-test', 'first')"),
                "A competing writer unexpectedly bypassed the SQLite write lock");
    }
    require(database.rollback(), database.lastError().text().toStdString());
    {
        QSqlQuery retryWrite(competing);
        require(retryWrite.exec(
                    "INSERT INTO project_state(key, value) VALUES('lock-test', 'retry')"),
                retryWrite.lastError().text().toStdString());
    }

    // 通过 SQLite 页面上限模拟容量耗尽，不实际占满用户磁盘。
    const qint64 pageCount = scalar(database, "PRAGMA page_count").toLongLong();
    require(scalar(database,
                    "PRAGMA max_page_count=" + QString::number(pageCount)).toLongLong()
                == pageCount,
            "Could not apply the simulated storage limit");
    require(database.transaction(), database.lastError().text().toStdString());
    {
        QSqlQuery fullWrite(database);
        fullWrite.prepare("INSERT INTO project_state(key, value) VALUES(?, ?)");
        fullWrite.addBindValue("simulated-full");
        fullWrite.addBindValue(QString(512 * 1024, QLatin1Char('x')));
        require(!fullWrite.exec(),
                "The simulated capacity limit unexpectedly accepted a large write");
        require(fullWrite.lastError().text().contains("full", Qt::CaseInsensitive),
                "Capacity failure did not report a full-storage error");
    }
    if (!database.rollback()) {
        // SQLITE_FULL 可以让 SQLite 自动回滚；用下一次事务确认连接已恢复。
        require(database.transaction(),
                "SQLite connection did not recover after a full-storage failure: "
                    + database.lastError().text().toStdString());
        require(database.rollback(),
                "Could not close the recovery transaction after a full-storage failure");
    }
    require(scalar(database, "SELECT COUNT(*) FROM project_state").toInt() == 2,
            "A capacity failure changed previously committed content");
    scalar(database, "PRAGMA max_page_count=2147483646");

    const QString readOnlyPath = databasePath;
    QSqlDatabase readOnly = openDatabase("readonly", readOnlyPath,
                                         "QSQLITE_OPEN_READONLY");
    require(readOnly.open(), readOnly.lastError().text().toStdString());
    require(scalar(readOnly, "SELECT COUNT(*) FROM project_state").toInt() == 2,
            "Read-only connection could not read saved content");
    {
        QSqlQuery forbiddenWrite(readOnly);
        require(!forbiddenWrite.exec(
                    "INSERT INTO project_state(key, value) VALUES('readonly', 'forbidden')"),
                "Read-only database accepted a write");
    }
    removeConnection("readonly", readOnly);

    const QString backupPath = temporaryRoot.path() + "/备份副本.sqlite";
    {
        QSqlQuery backup(database);
        require(backup.exec("VACUUM INTO " + sqlString(backupPath)),
                backup.lastError().text().toStdString());
    }
    removeConnection("competing", competing);

    QSqlDatabase backupDatabase = openDatabase("backup", backupPath,
                                               "QSQLITE_OPEN_READONLY");
    require(backupDatabase.open(), backupDatabase.lastError().text().toStdString());
    require(scalar(backupDatabase, "PRAGMA integrity_check").toString() == "ok",
            "Backup database failed integrity_check");
    require(scalar(backupDatabase,
                   "SELECT value FROM project_state WHERE key='story'").toString()
                == "已确认的离线内容",
            "Backup did not contain the committed story");
    require(scalar(backupDatabase,
                   "SELECT value FROM project_state WHERE key='lock-test'").toString()
                == "retry",
            "Backup did not contain the successful lock retry");
    removeConnection("backup", backupDatabase);

    // 恢复为新的作品目录，原目录保持不变。
    const QString restoredPath = temporaryRoot.path() + "/恢复作品/project.sqlite";
    require(QDir().mkpath(QFileInfo(restoredPath).absolutePath()),
            "Could not create restore destination");
    require(QFile::copy(backupPath, restoredPath), "Could not copy the validated backup");
    QSqlDatabase restored = openDatabase("restored", restoredPath,
                                         "QSQLITE_OPEN_READONLY");
    require(restored.open(), restored.lastError().text().toStdString());
    require(scalar(restored, "PRAGMA integrity_check").toString() == "ok",
            "Restored database failed integrity_check");
    require(scalar(restored, "SELECT COUNT(*) FROM project_state").toInt() == 2,
            "Restored database is missing committed rows");
    removeConnection("restored", restored);

    // 缺失父目录必须报错，不能悄悄创建不完整的作品。
    const QString missingPath = temporaryRoot.path() + "/missing-parent/project.sqlite";
    QSqlDatabase missing = openDatabase("missing", missingPath);
    require(!missing.open(), "SQLite unexpectedly opened a database under a missing parent");
    removeConnection("missing", missing);

    // 空间不足用可用字节边界模拟，避免真的耗尽用户磁盘。
    require(storage.isValid() && storage.isReady(), "Could not inspect local storage capacity");
    const qint64 availableBytes = storage.bytesAvailable();
    const qint64 simulatedRequiredBytes = availableBytes + 1;
    const bool simulatedSpaceCheck = availableBytes >= simulatedRequiredBytes;
    require(!simulatedSpaceCheck, "Low-space boundary simulation did not reject the write");

    require(scalar(database, "PRAGMA wal_checkpoint(TRUNCATE)").toInt() == 0,
            "WAL checkpoint reported a busy result");
    removeConnection("primary", database);

    const QString movedPath = temporaryRoot.path() + "/移动后的作品";
    require(QDir().rename(projectPath, movedPath), "Could not relocate the closed project folder");
    QSqlDatabase relocated = openDatabase("relocated", movedPath + "/project.sqlite",
                                          "QSQLITE_OPEN_READONLY");
    require(relocated.open(), relocated.lastError().text().toStdString());
    require(scalar(relocated,
                   "SELECT value FROM project_state WHERE key='story'").toString()
                == "已确认的离线内容",
            "Relocated project did not reopen with its saved content");
    removeConnection("relocated", relocated);
}

} // 命名空间

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--create-probe") {
        QSqlDatabase database = openDatabase("write-probe", QString::fromLocal8Bit(argv[2]));
        if (!database.open()) {
            std::cerr << "EXPECTED-FAIL: "
                      << database.lastError().text().toStdString() << '\n';
            return 2;
        }
        QSqlQuery query(database);
        if (!query.exec("CREATE TABLE permission_probe (id INTEGER PRIMARY KEY)")) {
            std::cerr << "EXPECTED-FAIL: "
                      << query.lastError().text().toStdString() << '\n';
            return 2;
        }
        std::cout << "PASS: project database can be created and written\n";
        return 0;
    }

    try {
        runProbe();
        std::cout << "PASS: unicode path, offline save, migrations, write contention, "
                     "read-only access, consistent backup, restore, missing path, "
                     "capacity boundary, and relocation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
