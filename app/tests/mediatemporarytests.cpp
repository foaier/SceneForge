#include "../src/platform/mediatemporarydirectory.h"
#include "../src/media/mediatemporarycleanupcontroller.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QtEndian>
#include <iostream>
#include <cstring>
#include <source_location>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <windows.h>
#include <winioctl.h>
#endif

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, const std::source_location where = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(where.line())+": "+message).toStdString()); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size(),"write fixture"); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly),"read fixture"); return file.readAll(); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer time; time.start();
    while (!done()&&time.elapsed()<15000) { QEventLoop loop; QTimer::singleShot(5,&loop,&QEventLoop::quit); loop.exec(); }
    require(done(),"async deadline");
}
QString payload(const QString& purpose)
{
    if (purpose=="media-probe") return "request.json";
    if (purpose=="video-proxy") return "proxy.mkv.part";
    if (purpose=="sequence-audio") return "decoded.wav.part";
    if (purpose=="sequence-render") return "preview.pcm.part";
    if (purpose=="sequence-export") return "output.wav.part";
    if (purpose=="sequence-picture") return "frames.rgba64.part";
    if (purpose=="sequence-motion") return "analysis.json.part";
    if (purpose=="audio-decode") return "decoded.wav";
    if (purpose=="media-check") return "original.mp4";
    if (purpose=="sound-mix") return "preview.pcm";
    if (purpose=="video-preview") return "frames.cache";
    return "speech.wav";
}
struct Child {
    QProcess process;
    QString path;
    Child(const QString& root,const QString& purpose="audio-decode") {
        process.start(QCoreApplication::applicationFilePath(),{"--hold",root,purpose});
        require(process.waitForStarted(5000),"start child");
        require(process.waitForReadyRead(5000),"child did not publish directory");
        path=QString::fromUtf8(process.readLine()).trimmed();
        require(path.startsWith(QDir(root).absolutePath()+"/job-")&&QFileInfo(path).isDir(),"child escaped test root");
    }
    void kill() { process.kill(); require(process.waitForFinished(5000)&&process.exitStatus()==QProcess::CrashExit,"terminate owned child"); }
    ~Child() { if(process.state()!=QProcess::NotRunning) { process.kill(); process.waitForFinished(5000); } }
};
void lifecycle(const QString& root)
{
    std::atomic_bool cancelled(false);
    for(const auto& purpose:QStringList{"audio-decode","media-check","sound-mix","speech-preview","speech-engine","video-preview","media-probe","video-proxy","sequence-audio","sequence-render","sequence-export","sequence-picture","sequence-motion"}) {
        QString path;
        {
            platform::MediaTemporaryDirectory dir(purpose,root); require(dir.isValid(),"create owned scratch"); path=dir.path();
            require(dir.filePath("../outside.wav").isEmpty()&&dir.filePath("notes.txt").isEmpty(),"unsafe output allowed");
            require(QFileInfo(dir.filePath(payload(purpose))).absolutePath()==dir.path(),"payload escaped owned directory");
            write(dir.filePath(payload(purpose)),"temporary-media");
            const auto result=platform::cleanupMediaTemporaryDirectories(root,cancelled);
            require(result.complete&&result.active==1&&result.removed==0&&QFileInfo::exists(path),"live task was reclaimed");
        }
        require(!QFileInfo::exists(path)&&!QFileInfo::exists(path+".lock"),"normal destruction leaked workspace or lock");
        Child child(root,purpose);
        const auto result=platform::cleanupMediaTemporaryDirectories(root,cancelled);
        require(result.active==1&&result.removed==0,"another live process was reclaimed");
        child.kill();
        const auto recovered=platform::cleanupMediaTemporaryDirectories(root,cancelled);
        require(recovered.complete&&recovered.removed==1&&recovered.retained==0&&!QFileInfo::exists(child.path),"abnormal exit was not recovered");
    }
    std::cout<<"PASS thirteen media purposes including WAV export, normal destruction, real active child locks, killed-process recovery and output-name restrictions\n";
}
void retainedAndCancelled(const QString& root)
{
    std::atomic_bool cancelled(false);
    require(QDir().mkpath(root),"root"); write(QDir(root).filePath("user-original.wav"),"original must stay");
    Child unknown(root); unknown.kill();
    const auto unknownFile=QDir(unknown.path).filePath("notes.txt"); write(unknownFile,"not a temporary payload");
    auto result=platform::cleanupMediaTemporaryDirectories(root,cancelled);
    require(result.retained==2&&result.removed==0&&read(QDir(unknown.path).filePath("decoded.wav"))=="child-media", "unknown content allowed partial directory removal");
    require(QFile::remove(unknownFile),"remove test notes");
    const auto marker=QDir(unknown.path).filePath(".sceneforge-media.json"); const auto original=read(marker);
    write(marker,"{\"version\":2}");
    result=platform::cleanupMediaTemporaryDirectories(root,cancelled);
    require(result.removed==0&&QFileInfo::exists(QDir(unknown.path).filePath("decoded.wav")),"unrecognized owner metadata reclaimed");
    write(marker,original);
    Child second(root); second.kill();
    result=platform::cleanupMediaTemporaryDirectories(root,cancelled,[&]{cancelled.store(true);});
    require(result.cancelled&&!result.complete&&result.removed==1,"cancel did not preserve remaining directory");
    cancelled.store(false); result=platform::cleanupMediaTemporaryDirectories(root,cancelled);
    require(result.complete&&result.removed==1&&read(QDir(root).filePath("user-original.wav"))=="original must stay","retry or original isolation failed");
    cancelled.store(true); require(platform::cleanupMediaTemporaryDirectories(root,cancelled).cancelled,"pre-cancel ignored");
    std::cout<<"PASS unknown files/future ownership retained intact, cancellation/remaining retry and original isolation\n";
}
#ifdef Q_OS_WIN
void junction(const QString& testRoot,const QString& link,const QString& target)
{
    require(QFileInfo(link).absoluteFilePath().startsWith(QDir(testRoot).absolutePath()+"/"),"junction outside fixture");
    require(QDir().mkdir(link),"junction directory");
    HANDLE handle=CreateFileW(reinterpret_cast<LPCWSTR>(link.utf16()),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    require(handle!=INVALID_HANDLE_VALUE,"open junction");
    const auto substitute=QStringLiteral("\\??\\")+QDir::toNativeSeparators(target);
    const auto print=QDir::toNativeSeparators(target);
    QByteArray data(16+(substitute.size()+print.size()+2)*2,'\0');
    qToLittleEndian<quint32>(IO_REPARSE_TAG_MOUNT_POINT,data.data());
    qToLittleEndian<quint16>(data.size()-8,data.data()+4);
    qToLittleEndian<quint16>(substitute.size()*2,data.data()+10);
    qToLittleEndian<quint16>((substitute.size()+1)*2,data.data()+12);
    qToLittleEndian<quint16>(print.size()*2,data.data()+14);
    std::memcpy(data.data()+16,substitute.utf16(),substitute.size()*2);
    std::memcpy(data.data()+16+(substitute.size()+1)*2,print.utf16(),print.size()*2);
    DWORD returned=0; const auto ok=DeviceIoControl(handle,FSCTL_SET_REPARSE_POINT,data.data(),DWORD(data.size()),nullptr,0,&returned,nullptr); CloseHandle(handle);
    require(ok&&QFileInfo(link).isJunction(),"set junction");
}
void windowsBoundaries(const QString& root)
{
    require(QDir().mkpath(root),"windows fixture");
    const auto managed=QDir(root).filePath("managed"),outside=QDir(root).filePath("outside");
    require(QDir().mkpath(outside),"outside directory"); write(QDir(outside).filePath("original.wav"),"outside-original");
    std::atomic_bool cancelled(false);
    Child blocked(managed); blocked.kill(); const auto file=QDir(blocked.path).filePath("decoded.wav");
    HANDLE held=CreateFileW(reinterpret_cast<LPCWSTR>(file.utf16()),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    require(held!=INVALID_HANDLE_VALUE,"hold payload");
    const auto failed=platform::cleanupMediaTemporaryDirectories(managed,cancelled); CloseHandle(held);
    require(failed.removed==0&&failed.retained==1&&QFileInfo::exists(QDir(blocked.path).filePath(".sceneforge-media.json")),"delete failure lost ownership/retry");
    require(platform::cleanupMediaTemporaryDirectories(managed,cancelled).removed==1,"delete retry failed");
    Child nested(managed,"video-preview"); nested.kill();
    const auto link=QDir(nested.path).filePath("frames.cache"); require(QFile::remove(link),"replace test payload"); junction(root,link,outside);
    const auto kept=platform::cleanupMediaTemporaryDirectories(managed,cancelled);
    require(kept.retained==1&&read(QDir(outside).filePath("original.wav"))=="outside-original","junction followed during deletion");
    require(RemoveDirectoryW(reinterpret_cast<LPCWSTR>(link.utf16())),"remove fixture junction itself");
    require(platform::cleanupMediaTemporaryDirectories(managed,cancelled).removed==1,"remaining owned marker cleanup");
    const auto rootLink=QDir(root).filePath("root-link"); junction(root,rootLink,managed);
    require(!platform::cleanupMediaTemporaryDirectories(rootLink,cancelled).error.isEmpty(),"root junction accepted");
    platform::MediaTemporaryDirectory invalid("audio-decode",rootLink); require(!invalid.isValid(),"writer accepted root junction");
    require(RemoveDirectoryW(reinterpret_cast<LPCWSTR>(rootLink.utf16())),"remove root link itself");
    std::cout<<"PASS actual Windows file-delete denial/retry and root/payload junction isolation\n";
}
#endif
void controllerAndBounds(const QString& root)
{
    require(QDir().mkpath(root),"bounds root");
    for(int i=0;i<4100;++i) write(QDir(root).filePath(QString::number(i)+".txt"),{});
    std::atomic_bool cancelled(false);
    const auto bounded=platform::cleanupMediaTemporaryDirectories(root,cancelled);
    require(!bounded.complete&&!bounded.error.isEmpty()&&bounded.inspected==4096&&bounded.removed==0,"scan limit failed");
    media::MediaTemporaryCleanupController controller(root);
    require(controller.start()&&controller.busy()&&!controller.start(),"overlapping cleanup allowed");
    waitFor([&]{return !controller.busy();});
    require(!controller.report().value("complete").toBool()&&controller.report().value("retained")==4096&&!controller.message().isEmpty(),controller.message());
    require(controller.start(),controller.message()); controller.cancel(); waitFor([&]{return !controller.busy();});
    require(!controller.report().value("complete").toBool(),"cancelled scan marked complete");
    std::cout<<"PASS bounded traversal, background controller, duplicate-start guard and cancellation\n";
}
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    if(app.arguments().size()==4&&app.arguments()[1]=="--hold") {
        platform::MediaTemporaryDirectory directory(app.arguments()[3],app.arguments()[2]);
        if(!directory.isValid()) return 2;
        write(directory.filePath(payload(app.arguments()[3])),"child-media");
        QTextStream output(stdout); output<<directory.path()<<'\n'; output.flush();
        return app.exec();
    }
    QTemporaryDir root;
    try {
        require(root.isValid(),"temporary root"); lifecycle(root.filePath("生命周期 空格")); retainedAndCancelled(root.filePath("retained"));
#ifdef Q_OS_WIN
        windowsBoundaries(root.filePath("boundaries"));
#endif
        controllerAndBounds(root.filePath("bounded")); return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
