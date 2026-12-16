// Private protocol aliases force KIO to keep a separate worker pool for
// each authentication mode. Changing the GUI environment per request
// cannot segregate queued work or already authenticated, idle workers.
#include "sftpauthworker.h"

#include <QLibrary>
#include <QObject>

class FlpyLinkAuthScope final : public QObject
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "uk.flpy.FlpyLink.SftpAuthScope" FILE "sftpauthworker.json")
};

extern "C" Q_DECL_EXPORT int kdemain(int argc, char **argv)
{
    if (argc != 4 || !SftpAuthWorker::selectAgent(argv[1])) return 1;
    // Hand the unchanged KIO channel to the native worker via the KF6
    // worker entry point. No second transport, proxy, shell or credential
    // handling: host verification and all file operations remain in KIO.
    const auto native = SftpAuthWorker::nativeWorker();
    if (native.isEmpty()) return 1;
    QLibrary library(native);
    library.setLoadHints(QLibrary::PreventUnloadHint);
    using Main = int (*)(int, char **);
    auto run = reinterpret_cast<Main>(library.resolve("kdemain"));
    if (!run) return 1;
    char sftp[] = "sftp";
    char *args[]{argv[0], sftp, argv[2], argv[3], nullptr};
    return run(4, args);
}

#include "sftpauthworker.moc"
