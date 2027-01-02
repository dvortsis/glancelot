#pragma once
// CLOUD-FILES tests, Windows only: the folder that they have for themselves, and what the shell itself does when it is asked to recycle something whose content is only online.
// The test program does it in a process of its own, started with --shell-delete and a path. It asks as Glancelot does, but it lets
// the shell go on where Glancelot refuses. So it takes only what is inside the folder that the tests have made for themselves.
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <cstdio>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace cloud_test {
// The same place for every run, so that one finds what another has left. The folder for temporary files can be a new one each time.
inline QString syncHome() {
    PWSTR found = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &found);
    const QString local = SUCCEEDED(result) ? QDir::cleanPath(QString::fromWCharArray(found)) : QString();
    CoTaskMemFree(found);
    return local.isEmpty() ? QString() : local + "/glancelot-cloud-files-test";
}
class ShellAnswers final : public IFileOperationProgressSink { // lives on the stack, and the shell is done with it before that ends
public:
    QStringList said;
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = id == __uuidof(IUnknown) || id == __uuidof(IFileOperationProgressSink) ? static_cast<IFileOperationProgressSink*>(this) : nullptr;
        return *object ? S_OK : E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem*) override {
        said << QString("%1 (flags 0x%2)").arg(flags & TSF_DELETE_RECYCLE_IF_POSSIBLE ? "means to recycle it" : "means to remove it for good").arg(flags, 0, 16);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem*, HRESULT result, IShellItem* recycled) override {
        said << QString("%1 (0x%2)").arg(FAILED(result) ? "failed" : recycled ? "recycled" : "removed for good").arg(quint32(result), 0, 16);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
};
inline int shellDelete(const QString& given) {
    const QString path = QDir::cleanPath(given), home = syncHome();
    if (home.isEmpty() || !QFileInfo(home + "/glancelot-test-folder").isFile() || !path.startsWith(home + '/', Qt::CaseInsensitive)) { std::puts("not a file of the tests"); return 2; }
    ShellAnswers answers;
    const auto end = [&](const char* what, HRESULT result) {
        answers.said << QString("%1 0x%2").arg(what).arg(quint32(result), 0, 16);
        std::puts(answers.said.join(", ").toUtf8().constData()); std::fflush(stdout);
        return 0;
    };
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); // the process ends right after this
    if (FAILED(result)) return end("no COM", result);
    IFileOperation* operation = nullptr;
    IShellItem* item = nullptr;
    result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation));
    if (FAILED(result)) return end("no file operation", result);
    result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOFX_EARLYFAILURE | FOF_NOCONFIRMMKDIR);
    if (FAILED(result)) return end("flags refused", result);
    result = SHCreateItemFromParsingName(QDir::toNativeSeparators(path).toStdWString().c_str(), nullptr, IID_PPV_ARGS(&item));
    if (FAILED(result)) return end("item not found", result);
    result = operation->DeleteItem(item, &answers);
    if (FAILED(result)) return end("not taken", result);
    result = operation->PerformOperations();
    BOOL aborted = FALSE;
    operation->GetAnyOperationsAborted(&aborted);
    item->Release(); operation->Release();
    return end(aborted ? "stopped by the shell, result" : "result", result);
}
}
