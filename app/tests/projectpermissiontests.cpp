#include "../src/project/projectcontroller.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
bool run(const QString& command, const QStringList& args)
{
    QProcess process; process.start(command, args);
    return process.waitForStarted(5000) && process.waitForFinished(10000)
        && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}
class TemporaryWriteDenial final {
public:
    explicit TemporaryWriteDenial(const QString& path) : m_path(path)
    {
        const auto base = QDir::cleanPath(QDir::tempPath()) + '/';
        require(QFileInfo(path).canonicalFilePath().startsWith(base, Qt::CaseInsensitive), "ACL target must be temporary");
        QProcess process; process.start("whoami.exe", {"/user", "/fo", "csv", "/nh"});
        require(process.waitForFinished(5000) && process.exitCode() == 0, "read current SID");
        m_sid = QRegularExpression("S-1-[0-9-]+").match(QString::fromLocal8Bit(process.readAllStandardOutput())).captured();
        require(!m_sid.isEmpty(), "SID missing");
    }
    bool deny() { m_applied = true; return run("icacls.exe", {m_path, "/deny", "*" + m_sid + ":(OI)(CI)(W)", "/T", "/C"}); }
    bool restore()
    {
        if (!m_applied) return true;
        const auto ok = run("icacls.exe", {m_path, "/remove:d", "*" + m_sid, "/T", "/C"});
        if (ok) m_applied = false;
        return ok;
    }
    ~TemporaryWriteDenial() { if (!restore()) std::cerr << "Failed to restore temporary fixture ACL.\n"; }
private:
    QString m_path;
    QString m_sid;
    bool m_applied = false;
};
void save(sceneforge::project::ProjectController& project)
{
    project.retrySave(); QElapsedTimer timeout; timeout.start();
    while (project.saveStatus() != "saved" && project.saveStatus() != "failed" && timeout.elapsed() < 6000) {
        QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec();
    }
}
void verify()
{
    QTemporaryDir root;
    sceneforge::project::ProjectController project;
    require(project.setLibraryRoot(root.path()) && project.createProject("Permission change", {}), project.errorMessage());
    require(project.updateDraftField("scriptText", QStringLiteral("权限变化前的正文")), "initial edit");
    save(project); require(project.saveStatus() == "saved", project.errorMessage());
    const auto path = project.currentProjectPath();
    TemporaryWriteDenial denial(path);
    require(denial.deny(), "apply temporary ACL");
    require(project.updateDraftField("scriptText", QStringLiteral("权限恢复后需要保存的草稿")), "edit denied");
    save(project);
    require(project.saveStatus() == "failed" && !project.errorMessage().isEmpty()
        && project.scriptText() == QStringLiteral("权限恢复后需要保存的草稿") && !project.closeProject(),
        "write permission revoked after open did not fail visibly and retain draft");
    require(denial.restore(), "restore temporary ACL");
    save(project);
    require(project.saveStatus() == "saved" && project.closeProject() && project.openProject(path)
        && project.scriptText() == QStringLiteral("权限恢复后需要保存的草稿"), project.errorMessage());
    require(project.closeProject(), project.errorMessage());
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("ProjectPermissionTests");
    try { verify(); std::cout << "Runtime NTFS write denial, draft preservation and save recovery passed.\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
