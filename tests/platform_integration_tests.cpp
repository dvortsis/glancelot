#ifdef _WIN32
#include "platform_fixture_capture.hpp"
#include "system_path_test_support.hpp"
#endif
#include "glancelot/platform_integration.hpp"
#include "../src/app/own_parts.hpp"
#include <QTest>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QScopeGuard>
#include <QUrl>
#include <filesystem>
#include <optional>

namespace {
// Asks as the window does and waits for the answer; nothing when it was cancelled or didn't come.
std::optional<bool> reveal(const QString& path) {
    const auto answer = glancelot::PlatformIntegration::revealInFileManager(path);
    if (!QTest::qWaitFor([&] { return answer.isFinished(); }, 10000) || answer.isCanceled()) return std::nullopt;
    return answer.result();
}
const std::optional shown(true), notShown(false);
} // namespace

#ifdef Q_OS_WIN
class PlatformIntegrationTests : public QObject {
    Q_OBJECT
    QTemporaryDir sandbox{QDir::tempPath()+"/glancelot-argv-XXXXXX"};
    QString originalCwd,directory,photo;
    QByteArray originalPath;
    QString native(const QString& path) const {return QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());}
    void verify(const QString& launcher,const QStringList& arguments,const QString& workingDirectory=QString()) {
        const auto& capture=platform_fixture::state();QVERIFY2(capture.error.isEmpty(),qPrintable(capture.error));
        QCOMPARE(capture.launches.size(),1);QCOMPARE(capture.nativeRecords.size(),1);
        QCOMPARE(capture.launches.first().program,launcher);QCOMPARE(capture.launches.first().arguments,arguments);
        QCOMPARE(capture.launches.first().workingDirectory,workingDirectory);
        QVERIFY(platform_fixture::samePath(capture.nativeRecords.first().value("cwd").toString(),
                                           workingDirectory.isEmpty()?directory:workingDirectory));
    }
    // SAFETY-02: system programs are started by the full path Windows reports, never by name.
    static QString systemProgram(UINT(WINAPI* folder)(LPWSTR,UINT),const QString& relative) {
        wchar_t buffer[MAX_PATH+1]{};folder(buffer,MAX_PATH+1);return QString::fromWCharArray(buffer)+relative;
    }
    static QString powershell(){return systemProgram(&GetSystemDirectoryW,"\\WindowsPowerShell\\v1.0\\powershell.exe");}
    void verifyShell() {
        const auto& capture=platform_fixture::state().shell;
        QCOMPARE(capture.calls,1);QCOMPARE(capture.count,UINT(1));QCOMPARE(capture.flags,DWORD(0));
        QVERIFY(platform_fixture::samePath(capture.folder,directory));QCOMPARE(capture.children.size(),1);
        QVERIFY(platform_fixture::samePath(capture.children.first(),photo));
        verifyOnlyTheShell();
    }
    // The last name is compared as text: Qt looks for a target behind everything that ends in .lnk, folders included.
    static bool sameItem(const QString& a,const QString& b) {
        const QString x=QDir::fromNativeSeparators(a),y=QDir::fromNativeSeparators(b);
        const auto i=x.lastIndexOf('/'),j=y.lastIndexOf('/');
        return i>0&&j>0&&x.mid(i).compare(y.mid(j),Qt::CaseInsensitive)==0&&platform_fixture::samePath(x.left(i),y.left(j));
    }
    void verifyOpened(const QString& folder) {
        const auto& capture=platform_fixture::state().execute;
        QCOMPARE(capture.calls,1);QCOMPARE(platform_fixture::state().shell.calls,0);
        QVERIFY2(sameItem(capture.folder,folder),qPrintable(capture.folder));
        QCOMPARE(capture.verb,QString("open"));QCOMPARE(capture.className,QString("Folder")); // nothing but the verb for folders
        QCOMPARE(capture.mask,ULONG(SEE_MASK_IDLIST|SEE_MASK_CLASSNAME|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI));
        QVERIFY(!capture.file);QVERIFY(!capture.parameters);QCOMPARE(capture.show,int(SW_SHOWNORMAL));
        verifyOnlyTheShell();
    }
    // The item is marked in its folder and not opened.
    void verifySelected(const QString& name) {
        const auto& capture=platform_fixture::state().shell;
        QCOMPARE(platform_fixture::state().execute.calls,0);QCOMPARE(capture.calls,1);QCOMPARE(capture.children.size(),1);
        QVERIFY2(capture.children.first().endsWith("\\"+name,Qt::CaseInsensitive),qPrintable(capture.children.first()));
        verifyOnlyTheShell();
    }
    static bool giveClass(const QString& folder,const QString& id,const QByteArray& key="CLSID") {
        const QByteArray text="[.ShellClassInfo]\r\n"+key+"="+id.toLatin1()+"\r\n";
        return pathtest::write(folder+"/desktop.ini",text)&&SetFileAttributesW(pathtest::raw(folder).c_str(),FILE_ATTRIBUTE_SYSTEM); // or Windows ignores the file
    }
    // Nothing was asked for, which is right only if the shell has no path for the item or takes it for another one.
    void verifyRefused(const QString& item) {
        QCOMPARE(platform_fixture::state().execute.calls,0);QCOMPARE(platform_fixture::state().shell.calls,0);
        QVERIFY(platform_fixture::state().launches.isEmpty());
        const QString path=shellPath(item);QVERIFY2(path.isEmpty()||!sameItem(path,item),qPrintable(path));
    }
    static QString shellPath(const QString& item) {
        const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
        PIDLIST_ABSOLUTE list=nullptr;PWSTR text=nullptr;QString path;
        if(SUCCEEDED(SHParseDisplayName(QDir::toNativeSeparators(item).toStdWString().c_str(),nullptr,&list,0,nullptr))&&list
           &&SUCCEEDED(SHGetNameFromIDList(list,SIGDN_FILESYSPATH,&text))){path=QString::fromWCharArray(text);CoTaskMemFree(text);}
        ILFree(list);if(SUCCEEDED(com))CoUninitialize();
        return path;
    }
    // No program is started, and the shell is asked on a thread of its own with a COM apartment of its own.
    void verifyOnlyTheShell() {
        const auto& capture=platform_fixture::state();
        QVERIFY(capture.launches.isEmpty());QVERIFY(capture.thread!=0);QVERIFY(capture.thread!=GetCurrentThreadId());
        QVERIFY(capture.apartment==APTTYPE_STA||capture.apartment==APTTYPE_MAINSTA);
    }
    static bool makeFile(const QString& path) {
        QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write("generated")==9;
    }
    void verifyApartmentUninitialized() {
        const HRESULT result=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
        if(SUCCEEDED(result))CoUninitialize();QCOMPARE(result,HRESULT(S_OK));
    }
private slots:
    void initTestCase() {
        QVERIFY(sandbox.isValid());originalCwd=QDir::currentPath();originalPath=qgetenv("PATH");
        QVERIFY(QFileInfo::exists(platform_fixture::helperProgram()));
        const auto helper=QFileInfo(platform_fixture::helperProgram());
        const auto found=QStandardPaths::findExecutable(helper.fileName(),{helper.absolutePath()});
        QVERIFY(platform_fixture::samePath(found,helper.absoluteFilePath()));
        QVERIFY(helper.absolutePath().contains(QString::fromUtf8("☂ 🧪")));
        directory=sandbox.filePath(QString::fromUtf8("working ' ; $() ☂ 🧪 space"));QVERIFY(QDir().mkdir(directory));
        photo=QDir(directory).filePath(QString::fromUtf8("photo ' ; $() 🙂.png"));
        QFile file(photo);QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write("generated"),qint64(9));file.close();
        QVERIFY(QDir::setCurrent(directory));verifyApartmentUninitialized();
    }
    void init() {
        platform_fixture::state()={};auto& capture=platform_fixture::state();capture.captureRoot=sandbox.path();
        capture.terminalExecutable="C:/controlled Windows Terminal/wt.exe";
    }
    void invalidPathsNeverLaunch() {
        QCOMPARE(reveal(""),notShown);
        QCOMPARE(reveal(sandbox.filePath("missing.png")),notShown);
        QVERIFY(!glancelot::PlatformIntegration::openTerminal(""));
        QVERIFY(!glancelot::PlatformIntegration::openTerminal(sandbox.filePath("missing")));
        QVERIFY(platform_fixture::state().launches.isEmpty());QCOMPARE(platform_fixture::state().shell.calls,0);
        QCOMPARE(platform_fixture::state().execute.calls,0);
    }
    void revealOpensAFolder() {QCOMPARE(reveal(directory),shown);verifyOpened(directory);}
    void revealSelectsAFile() {QCOMPARE(reveal(photo),shown);verifyShell();}
    void aFailureIsReportedAndNothingElseIsTried() {
        platform_fixture::state().shell.result=E_FAIL;platform_fixture::state().execute.result=FALSE;
        QCOMPARE(reveal(photo),notShown);verifyShell();
        platform_fixture::state().shell={};
        QCOMPARE(reveal(directory),notShown);verifyOpened(directory);
    }
    void unusualNames_data() {
        QTest::addColumn<QString>("name");
        for(const char* name:{"a, b,,c","two  spaces","100% %20 %TEMP%","take #1","you & me","-select","--trip=1,2","\u5199\u771f \u00e9t\u00e9",
                              "Trip.{2019}","trip.lnk","trip.exe","trip.zip"})QTest::newRow(name)<<QString::fromUtf8(name);
    }
    void unusualNames() {
        QFETCH(QString,name);
        QTemporaryDir root(sandbox.filePath("names-XXXXXX"));QVERIFY(root.isValid());
        const QString folder=root.filePath(name),file=QDir(folder).filePath(name+".png");
        QVERIFY(QDir().mkdir(folder)&&makeFile(file));
        QCOMPARE(reveal(folder),shown);verifyOpened(folder);
        platform_fixture::state().execute={};
        QCOMPARE(reveal(file),shown);verifySelected(name+".png");
        QVERIFY2(sameItem(platform_fixture::state().shell.folder,folder),qPrintable(platform_fixture::state().shell.folder));
    }
    // A file that leads somewhere else, or that could be started, is only ever marked.
    void nothingIsFollowedOrStarted_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("shortcut to a folder")<<"to folder.lnk";
        QTest::newRow("shortcut to a file")<<"to file.lnk";
        QTest::newRow("program")<<"tool.exe";
        QTest::newRow("archive")<<"photos.zip";
        QTest::newRow("folder with a class")<<"photos.{20D04FE0-3AEA-1069-A2D8-08002B30309D}";
        QTest::newRow("folder with a class in a file")<<"styled CLSID";
        QTest::newRow("folder with a view in a file")<<"styled UICLSID";
        QTest::newRow("folder with a class, slash at the end")<<"photos.{20D04FE0-3AEA-1069-A2D8-08002B30309D}/";
    }
    void nothingIsFollowedOrStarted() {
        QFETCH(QString,name);
        QTemporaryDir root(sandbox.filePath("links-XXXXXX"));QVERIFY(root.isValid());
        const QString item=root.filePath(name);
        if(name.startsWith("to "))QVERIFY(QFile::link(name.contains("folder")?directory:photo,item));
        else if(name.contains('{'))QVERIFY(QDir().mkdir(item));
        else if(name.startsWith("styled "))QVERIFY(QDir().mkdir(item)&&giveClass(item,"{20D04FE0-3AEA-1069-A2D8-08002B30309D}",name.mid(7).toLatin1()));
        else QVERIFY(makeFile(item));
        const auto answer=reveal(item);
        const QString asked=name.endsWith('/')?item.chopped(1):item;
        if(answer==notShown)verifyRefused(asked);
        else {QCOMPARE(answer,shown);verifySelected(QFileInfo(asked).fileName());}
    }
    // A folder above the item can stand for something else. The item itself is shown, or nothing.
    void onlyTheItemThatWasAskedFor_data() {
        QTest::addColumn<QByteArray>("key");QTest::addColumn<bool>("folder");
        for(const char* key:{"","CLSID","UICLSID"})for(const bool folder:{true,false}) {
            const QByteArray label=QByteArray(folder?"folder below ":"file below ")+(*key?key:"a class in the name");
            QTest::newRow(label.constData())<<QByteArray(key)<<folder;
        }
    }
    void onlyTheItemThatWasAskedFor() {
        QFETCH(QByteArray,key);QFETCH(bool,folder);
        const QString id="{59031a47-3f72-44a7-89c5-5595fe6b30ee}";
        QTemporaryDir root(sandbox.filePath("above-XXXXXX"));QVERIFY(root.isValid());
        const QString above=root.filePath(key.isEmpty()?QString("photos."+id):QString("photos")),item=above+(folder?"/Downloads":"/a.png");
        QVERIFY(QDir().mkdir(above));
        if(!key.isEmpty())QVERIFY(giveClass(above,id,key));
        QVERIFY(folder?QDir().mkdir(item):makeFile(item));
        const auto answer=reveal(item);const auto& capture=platform_fixture::state();
        const QString seen=capture.execute.calls?capture.execute.folder:capture.shell.children.value(0);
        if(answer==notShown){verifyRefused(item);return;}
        QCOMPARE(answer,shown);QCOMPARE(capture.execute.calls+capture.shell.calls,1);
        QVERIFY2(sameItem(seen,item),qPrintable(seen));
        if(!folder)QCOMPARE(capture.execute.calls,0); // a file is never opened
        verifyOnlyTheShell();
    }
    // Another way to write the same path names the same item.
    void otherSpellings_data() {
        QTest::addColumn<bool>("shortName");QTest::addColumn<bool>("file");
        QTest::newRow("folder, other case")<<false<<false;QTest::newRow("file, other case")<<false<<true;
        QTest::newRow("folder, short name")<<true<<false;QTest::newRow("file, short name")<<true<<true;
    }
    void otherSpellings() {
        QFETCH(bool,shortName);QFETCH(bool,file);
        QTemporaryDir root(sandbox.filePath("spelling-XXXXXX"));QVERIFY(root.isValid());
        const QString folder=root.filePath("Long Folder Name"),item=file?folder+"/Long Photo Name.png":folder;
        QVERIFY(QDir().mkdir(folder)&&makeFile(folder+"/Long Photo Name.png"));
        QString spelled=item.toUpper();
        if(shortName) {
            spelled=pathtest::shortName(item);
            if(spelled.isEmpty())QSKIP("This drive makes no short names.");
        }
        QVERIFY(spelled!=item);
        QCOMPARE(reveal(spelled),shown);
        const auto& capture=platform_fixture::state();const QString seen=file?capture.shell.children.value(0):capture.execute.folder;
        QCOMPARE(capture.execute.calls,file?0:1);QCOMPARE(capture.shell.calls,file?1:0);
        QVERIFY2(platform_fixture::samePath(seen,item),qPrintable(seen));
        verifyOnlyTheShell();
    }
    // The folder's path is short enough for the shell, and the path of the file in it isn't.
    void aClassCloseToTheLimit() {
        pathtest::Folder root;QVERIFY(root.valid());
        const QString item=root.path(QString(250-root.path().size()-1,'x'));QCOMPARE(item.size(),250);
        QVERIFY(pathtest::makeFolder(item)&&giveClass(item,"{20D04FE0-3AEA-1069-A2D8-08002B30309D}"));
        QVERIFY(reveal(item).has_value());
        QCOMPARE(platform_fixture::state().execute.calls,0);QVERIFY(platform_fixture::state().launches.isEmpty());
    }
    // A path that only the \\?\ form reaches: the item is shown, or the answer is no.
    void aVeryLongPath_data() {QTest::addColumn<bool>("file");QTest::newRow("folder")<<false;QTest::newRow("file")<<true;}
    void aVeryLongPath() {
        QFETCH(bool,file);
        pathtest::Folder root;QVERIFY(root.valid());
        const QString folder=root.path(QString(150,'x'))+'/'+QString(150,'y'),item=file?folder+"/a.png":folder;
        QVERIFY(pathtest::makeFolder(root.path(QString(150,'x')))&&pathtest::makeFolder(folder));
        if(file)QVERIFY(pathtest::write(item,"generated"));
        const auto answer=reveal(item);const auto& capture=platform_fixture::state();
        QVERIFY(answer.has_value());QVERIFY(capture.launches.isEmpty());
        QCOMPARE(capture.execute.calls,*answer&&!file?1:0);QCOMPARE(capture.shell.calls,*answer&&file?1:0);
        if(*answer) { // the shell may answer with short names here
            const QString seen=file?capture.shell.children.value(0):capture.execute.folder;std::error_code error;
            QVERIFY2(std::filesystem::equivalent(pathtest::raw(seen),pathtest::raw(item),error),qPrintable(seen));
        }
    }
    // DiagnosticsFolder's way, on a worker of its own: the apartment that is there stays, and none is left behind.
    void theCallersApartmentIsKept() {
        verifyApartmentUninitialized();
        QVERIFY(glancelot::PlatformIntegration::revealInFileManagerAndWait(directory));verifyApartmentUninitialized();
        const HRESULT result=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
        struct Balance {HRESULT result;~Balance(){if(SUCCEEDED(result))CoUninitialize();}} balance{result};
        QCOMPARE(result,HRESULT(S_OK));
        QVERIFY(glancelot::PlatformIntegration::revealInFileManagerAndWait(photo));QCOMPARE(platform_fixture::state().shell.calls,1);
        const HRESULT nested=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
        if(SUCCEEDED(nested))CoUninitialize();QCOMPARE(nested,HRESULT(S_FALSE));
    }
    void terminalDirectoryAndFileParentRoundtrip_data() {
        QTest::addColumn<bool>("file");QTest::newRow("directory")<<false;QTest::newRow("file")<<true;
    }
    void terminalDirectoryAndFileParentRoundtrip() {
        QFETCH(bool,file);QVERIFY(glancelot::PlatformIntegration::openTerminal(file?photo:directory));
        // SAFETY-01: the folder is only the working directory, never an argument wt.exe parses.
        verify(platform_fixture::state().terminalExecutable,{"-d","."},native(directory));
        QCOMPARE(platform_fixture::state().lookupCalls,1);
    }
    void terminalRootRoundtrip() {
        QVERIFY(glancelot::PlatformIntegration::openTerminal(QDir::rootPath()));
        verify(platform_fixture::state().terminalExecutable,{"-d","."},native(QDir::rootPath()));
    }
    void terminalLiteralFallbackAndControlledFailure_data() {
        QTest::addColumn<bool>("wtPresent");QTest::addColumn<bool>("psSucceeds");
        QTest::newRow("missing-wt")<<false<<true;QTest::newRow("failed-wt")<<true<<true;
        QTest::newRow("both-fail")<<true<<false;QTest::newRow("ps-fails")<<false<<false;
    }
    void terminalLiteralFallbackAndControlledFailure() {
        QFETCH(bool,wtPresent);QFETCH(bool,psSucceeds);auto& capture=platform_fixture::state();
        if(!wtPresent)capture.terminalExecutable.clear();else capture.launchResults.push_back(false);
        capture.launchResults.push_back(psSucceeds);
        QCOMPARE(glancelot::PlatformIntegration::openTerminal(photo),psSucceeds);
        QCOMPARE(capture.lookupCalls,1);QCOMPARE(capture.launches.size(),wtPresent?2:1);
        if(wtPresent){
            QCOMPARE(capture.launches.first().program,capture.terminalExecutable);
            QCOMPARE(capture.launches.first().arguments,QStringList({"-d","."}));
            QCOMPARE(capture.launches.first().workingDirectory,native(directory));
        }
        // SAFETY-01: PowerShell's only command is constant; the folder is just its working directory.
        QCOMPARE(capture.launches.last().program,powershell());
        QCOMPARE(capture.launches.last().arguments,QStringList({"-NoExit","-Command","Set-Location -LiteralPath ([Environment]::CurrentDirectory)"}));
        QCOMPARE(capture.launches.last().workingDirectory,native(directory));
        QCOMPARE(capture.nativeRecords.size(),psSucceeds?1:0);QVERIFY2(capture.error.isEmpty(),qPrintable(capture.error));
    }
    void nativeArgumentEdgeCases_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("no-payload")<<QStringList{};
        QTest::newRow("empty")<<QStringList{""};
        QTest::newRow("quotes-and-slashes")<<QStringList{"a\"b","space trailing\\","\\\\",""};
        QTest::newRow("literal-metacharacters")<<QStringList{QString::fromUtf8("☂ 🧪 🙂"),"' ; $() & | < > % !","--a=b"};
        QStringList maximum;for(int i=0;i<64;++i)maximum.append("x");
        QTest::newRow("maximum-argument-count")<<maximum;
        QTest::newRow("maximum-character-budget")<<QStringList{QString(20000,'x')};
    }
    void nativeArgumentEdgeCases() {
        QFETCH(QStringList,arguments);
        const auto result=platform_fixture::captureArguments(arguments,directory);
        QVERIFY2(result.has_value(),qPrintable(platform_fixture::state().error));
        QCOMPARE(result->value("arguments").toArray(),QJsonArray::fromStringList(arguments));
    }
    void helperRejectsInvalidControlsAndExistingOutput_data() {
        QTest::addColumn<QString>("kind");
        for(const auto* kind:{"missing","nonce","root","size","count","existing"})QTest::newRow(kind)<<QString(kind);
    }
    void helperRejectsInvalidControlsAndExistingOutput() {
        QFETCH(QString,kind);const auto nonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto destination=sandbox.filePath("capture-"+nonce+".json");
        auto env=QProcessEnvironment::systemEnvironment();env.insert("GLANCELOT_TEST_ARGV_ROOT",kind=="root"?directory:sandbox.path());
        QStringList arguments{kind=="nonce"?"../invalid":nonce};
        if(kind=="missing")arguments.clear();
        if(kind=="size")arguments.append(QString(20001,'x'));
        if(kind=="count")for(int i=0;i<65;++i)arguments.append("x");
        if(kind=="existing"){QFile file(destination);QVERIFY(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));QCOMPARE(file.write("preserve"),qint64(8));}
        QProcess child;child.setProcessEnvironment(env);child.setWorkingDirectory(directory);child.start(platform_fixture::helperProgram(),arguments);
        QVERIFY(child.waitForStarted(2000));
        if(!child.waitForFinished(2000)){child.kill();child.waitForFinished(1000);QFAIL("Helper control rejection timed out");}
        QCOMPARE(child.exitStatus(),QProcess::NormalExit);QVERIFY(child.exitCode()!=0);QCOMPARE(child.state(),QProcess::NotRunning);
        if(kind=="existing"){QFile file(destination);QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),QByteArray("preserve"));}
        else QVERIFY(!QFileInfo::exists(destination));
    }
    void cleanupTestCase() {
        QCOMPARE(qgetenv("PATH"),originalPath);verifyApartmentUninitialized();QVERIFY(QDir::setCurrent(originalCwd));
    }
};
#else

class PlatformIntegrationTests : public QObject {
    Q_OBJECT
#ifndef Q_OS_WIN
    QTemporaryDir launchers;
    QByteArray originalPath, originalTerminal, originalCapture;
    bool hadPath{}, hadTerminal{}, hadCapture{};
    QString capturePath;
    void verifyLaunch(const QString& launcher, const QStringList& arguments, const QString& cwd) {
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(capturePath), 10000);
        QFile file(capturePath); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto json = QJsonDocument::fromJson(file.readAll()).object(); file.close();
        QCOMPARE(json.value("launcher").toString(), launcher);
        QCOMPARE(json.value("arguments").toArray(), QJsonArray::fromStringList(arguments));
        QCOMPARE(json.value("cwd").toString(), cwd);
        QVERIFY(QFile::remove(capturePath));
    }
    void verifyReveal(const QString& path) {
        const QFileInfo info(path);
        const QString folder = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
        const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(folder, "/;'$()&,"));
        verifyLaunch("xdg-open", {"file://" + encoded}, QDir::currentPath());
    }
#endif
private slots:
    void initTestCase() {
#ifndef Q_OS_WIN
        QVERIFY(launchers.isValid());
        capturePath = launchers.filePath("request.json");
        hadPath = qEnvironmentVariableIsSet("PATH"); originalPath = qgetenv("PATH");
        hadTerminal = qEnvironmentVariableIsSet("TERMINAL"); originalTerminal = qgetenv("TERMINAL");
        hadCapture = qEnvironmentVariableIsSet("GLANCELOT_TEST_LAUNCH_CAPTURE"); originalCapture = qgetenv("GLANCELOT_TEST_LAUNCH_CAPTURE");
        for (const auto* name : {"xdg-open", "x-terminal-emulator"})
            QVERIFY(QFile::link(QCoreApplication::applicationFilePath(), launchers.filePath(name)));
        qputenv("PATH", launchers.path().toUtf8()); qunsetenv("TERMINAL");
        qputenv("GLANCELOT_TEST_LAUNCH_CAPTURE", capturePath.toUtf8());
#endif
    }
    void cleanupTestCase() {
#ifndef Q_OS_WIN
        if (hadPath) qputenv("PATH", originalPath); else qunsetenv("PATH");
        if (hadTerminal) qputenv("TERMINAL", originalTerminal); else qunsetenv("TERMINAL");
        if (hadCapture) qputenv("GLANCELOT_TEST_LAUNCH_CAPTURE", originalCapture); else qunsetenv("GLANCELOT_TEST_LAUNCH_CAPTURE");
#endif
    }

    void revealInvalidOrMissingPathReturnsFalse() {
        QCOMPARE(reveal(""), notShown);
        QCOMPARE(reveal("C:/nonexistent_file_path_12345.png"), notShown);
#ifndef Q_OS_WIN
        QVERIFY(!QFileInfo::exists(capturePath));
#endif
    }

    void openTerminalInvalidOrMissingPathReturnsFalse() {
        QVERIFY(!glancelot::PlatformIntegration::openTerminal(""));
        QVERIFY(!glancelot::PlatformIntegration::openTerminal("C:/nonexistent_dir_path_12345"));
#ifndef Q_OS_WIN
        QVERIFY(!QFileInfo::exists(capturePath));
#endif
    }

    void revealValidTempDirReturnsTrue() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        QVERIFY(QFileInfo(tempDir.path()).isDir());
        QCOMPARE(reveal(tempDir.path()), shown);
#ifndef Q_OS_WIN
        verifyReveal(tempDir.path());
#endif
    }

    void openTerminalRootDirectoryReturnsTrue() {
        const QString root = QDir::rootPath();
        QVERIFY(QFileInfo::exists(root));
        QVERIFY(glancelot::PlatformIntegration::openTerminal(root));
#ifndef Q_OS_WIN
        verifyLaunch("x-terminal-emulator", {}, root);
#endif
    }

    void revealDirectoryVsFileBehaviors() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dirPath = tempDir.path();
        QVERIFY(QFileInfo(dirPath).isDir());
        QCOMPARE(reveal(dirPath), shown);
#ifndef Q_OS_WIN
        verifyReveal(dirPath);
#endif

        QFile tempFile(QDir(dirPath).filePath("sample.png"));
        QVERIFY(tempFile.open(QIODevice::WriteOnly));
        tempFile.close();
        const QString filePath = tempFile.fileName();
        QVERIFY(QFileInfo(filePath).isFile());
        QCOMPARE(reveal(filePath), shown);
#ifndef Q_OS_WIN
        verifyReveal(filePath);
#endif
    }

    void pathsWithSpacesAndUnicodeValidation() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        QDir dir(tempDir.path());
        const QString unicodeDirName = QString::fromUtf8("folder with spaces \u2602 \u00e9");
        QVERIFY(dir.mkdir(unicodeDirName));
        const QString subPath = dir.filePath(unicodeDirName);
        QVERIFY(QFileInfo::exists(subPath));
        QFileInfo fi(subPath);
        QVERIFY(fi.isDir());

        // Validate reveal on directory containing spaces and unicode characters
        QCOMPARE(reveal(subPath), shown);
#ifndef Q_OS_WIN
        verifyReveal(subPath);
#endif
    }
#ifndef Q_OS_WIN
    // The names as they have to stand in the URL, written out by hand.
    void unusualNames_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("inUrl");
        const auto row = [](const char* label, const char* name, const char* inUrl) { QTest::newRow(label) << QString::fromUtf8(name) << QString(inUrl); };
        row("commas and spaces", "a, b,,c", "a,%20b,,c");
        row("percent", "100% %20 sure", "100%25%20%2520%20sure");
        row("hash and question mark", "take #1 ?", "take%20%231%20%3F");
        row("ampersand", "you & me", "you%20&%20me");
        row("leading dash", "-select", "-select");
        row("quotes", "say \"hi\", it's", "say%20%22hi%22,%20it's");
        row("other letters", "\u5199\u771f \u00e9t\u00e9", "%E5%86%99%E7%9C%9F%20%C3%A9t%C3%A9");
        row("backslash", "a\\b", "a%5Cb");
        row("control characters", "tab\t, bell\a", "tab%09,%20bell%07");
        row("lnk", "trip.lnk", "trip.lnk");
        row("exe", "trip.exe", "trip.exe");
    }
    void unusualNames() {
        QFETCH(QString, name);
        QFETCH(QString, inUrl);
        QTemporaryDir root; QVERIFY(root.isValid());
        const QString folder = root.filePath(name), url = "file://" + root.path() + '/' + inUrl;
        QVERIFY(QDir().mkdir(folder));
        QFile file(folder + '/' + name + ".png"); QVERIFY(file.open(QIODevice::WriteOnly)); file.close();
        QCOMPARE(reveal(folder), shown);
        verifyLaunch("xdg-open", {url}, QDir::currentPath());
        QCOMPARE(reveal(file.fileName()), shown);
        verifyLaunch("xdg-open", {url}, QDir::currentPath());
    }
    // What the app itself leaves out is there for the programs that are opened from it, and gone again afterwards.
    void openedProgramsGetWhatTheAppLeavesOut_data() { QTest::addColumn<bool>("terminal"); QTest::newRow("a folder") << false; QTest::newRow("a terminal") << true; }
    void openedProgramsGetWhatTheAppLeavesOut() {
        QFETCH(bool, terminal);
        QTemporaryDir root; QVERIFY(root.isValid());
        const QByteArray value = QString::fromUtf8("a folder \u00e9").toLocal8Bit();
        qputenv("GLANCELOT_TEST_LEFT_OUT", value);
        glancelot::own_parts::forTheRun().emplace({"GLANCELOT_TEST_LEFT_OUT", "GLANCELOT_TEST_NOT_SET"});
        const auto over = qScopeGuard([] { glancelot::own_parts::forTheRun().reset(); qunsetenv("GLANCELOT_TEST_LEFT_OUT"); });
        QVERIFY(!qEnvironmentVariableIsSet("GLANCELOT_TEST_LEFT_OUT"));
        {
            const glancelot::own_parts::OpeningAProgram one;
            { const glancelot::own_parts::OpeningAProgram another; }
            QCOMPARE(qgetenv("GLANCELOT_TEST_LEFT_OUT"), value); QVERIFY(!qEnvironmentVariableIsSet("GLANCELOT_TEST_NOT_SET"));
        }
        QVERIFY(!qEnvironmentVariableIsSet("GLANCELOT_TEST_LEFT_OUT"));
        if (terminal) QVERIFY(glancelot::PlatformIntegration::openTerminal(root.path())); else QCOMPARE(reveal(root.path()), shown);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(capturePath), 10000);
        QFile file(capturePath); QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).object().value("kept").toString().toLocal8Bit(), value);
        file.close(); QVERIFY(QFile::remove(capturePath));
        QVERIFY(!qEnvironmentVariableIsSet("GLANCELOT_TEST_LEFT_OUT"));
    }
    // DiagnosticsFolder's way, on a worker of its own.
    void theWaitingWayDoesTheSame() {
        QTemporaryDir root; QVERIFY(root.isValid());
        QVERIFY(glancelot::PlatformIntegration::revealInFileManagerAndWait(root.path()));
        verifyReveal(root.path());
        QVERIFY(!glancelot::PlatformIntegration::revealInFileManagerAndWait(root.filePath("missing")));
        QVERIFY(!glancelot::PlatformIntegration::revealInFileManagerAndWait({}));
        QVERIFY(!QFileInfo::exists(capturePath));
    }
    void aVeryLongPath() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const QString inside = QString(200, 'x') + '/' + QString(200, 'y');
        QVERIFY(QDir(root.path()).mkpath(inside));
        QCOMPARE(reveal(root.filePath(inside)), shown);
        verifyLaunch("xdg-open", {"file://" + root.filePath(inside)}, QDir::currentPath());
    }
    void twoSlashesAtTheStartAreNoComputer() {
        QTemporaryDir root; QVERIFY(root.isValid());
        QCOMPARE(reveal('/' + root.path()), shown);
        verifyLaunch("xdg-open", {"file://" + root.path()}, QDir::currentPath());
    }
    void terminalFileParentAndLiteralPath() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto name = QString::fromUtf8("space ' ; $() \u2602 \u00e9");
        QVERIFY(QDir(root.path()).mkdir(name));
        const auto directory = QDir(root.path()).filePath(name);
        QFile file(QDir(directory).filePath("photo ' ; $.png"));
        QVERIFY(file.open(QIODevice::WriteOnly)); file.close();
        QVERIFY(glancelot::PlatformIntegration::openTerminal(file.fileName()));
        verifyLaunch("x-terminal-emulator", {}, directory);
        QCOMPARE(reveal(file.fileName()), shown);
        verifyReveal(file.fileName());
    }
    void terminalOverrideAndMissingLaunchers() {
        QTemporaryDir folder; QVERIFY(folder.isValid());
        const auto custom = launchers.filePath("custom-terminal");
        QVERIFY(QFile::link(QCoreApplication::applicationFilePath(), custom));
        qputenv("TERMINAL", custom.toUtf8());
        QVERIFY(glancelot::PlatformIntegration::openTerminal(folder.path()));
        verifyLaunch("custom-terminal", {}, folder.path());
        // A missing override falls back to the supported PATH candidate.
        qputenv("TERMINAL", launchers.filePath("missing-terminal").toUtf8());
        QVERIFY(glancelot::PlatformIntegration::openTerminal(folder.path()));
        verifyLaunch("x-terminal-emulator", {}, folder.path());
        qunsetenv("TERMINAL");
        QVERIFY(QFile::remove(launchers.filePath("x-terminal-emulator")));
        QVERIFY(QFile::remove(launchers.filePath("xdg-open")));
        QVERIFY(!glancelot::PlatformIntegration::openTerminal(folder.path()));
        QCOMPARE(reveal(folder.path()), notShown);
        QVERIFY(!QFileInfo::exists(capturePath));
    }
#endif
};

#endif
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
#ifndef Q_OS_WIN
    const auto name = QFileInfo(QString::fromLocal8Bit(argv[0])).fileName();
    if (name == "xdg-open" || name == "x-terminal-emulator" || name == "custom-terminal") {
        const auto destination = qEnvironmentVariable("GLANCELOT_TEST_LAUNCH_CAPTURE");
        if (destination.isEmpty()) return 91;
        QSaveFile file(destination);
        const auto bytes = QJsonDocument(QJsonObject{{"launcher", name},
            {"arguments", QJsonArray::fromStringList(app.arguments().mid(1))},
            {"cwd", QDir::currentPath()}, {"kept", qEnvironmentVariable("GLANCELOT_TEST_LEFT_OUT")}}).toJson();
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit() ? 0 : 92;
    }
#endif
    PlatformIntegrationTests tests;
#ifdef Q_OS_WIN
    return QTest::qExec(&tests, app.arguments());
#else
    return QTest::qExec(&tests, argc, argv);
#endif
}
#include "platform_integration_tests.moc"
