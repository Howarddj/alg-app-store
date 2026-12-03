#include "package_manager.h"
#include "../utils/logger.h"
#include <QStandardPaths>
#include <QFile>
#include <QSettings>

PackageManager& PackageManager::instance() {
    static PackageManager instance;
    return instance;
}

PackageManager::PackageManager()
    : QObject(nullptr)
    , m_process(std::make_unique<QProcess>()) {
    
    detectHelper();
    
    connect(m_process.get(), &QProcess::finished, 
            this, &PackageManager::onProcessFinished);
    connect(m_process.get(), &QProcess::errorOccurred,
            this, &PackageManager::onProcessError);
    connect(m_process.get(), &QProcess::readyReadStandardOutput,
            this, &PackageManager::onProcessOutput);
    connect(m_process.get(), &QProcess::readyReadStandardError,
            this, &PackageManager::onProcessOutput);
}

PackageManager::~PackageManager() {
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        m_process->waitForFinished(3000);
    }
}

namespace {
const char* kAurHelperKey = "aurHelper";
const char* kSettingsOrg = "Arch Linux GUI";
const char* kSettingsApp = "alg-app-store";
} // namespace

void PackageManager::detectHelper() {
    const auto helpers = availableAurHelpers();
    if (helpers.isEmpty()) {
        m_helper = Helper::Pacman;
        Logger::info("No AUR helper found (yay or paru), using pacman only");
        return;
    }
    
    // A saved choice wins if that helper is still installed; otherwise the first one found.
    // When both are installed and nothing is saved, the GUI asks before AUR operations.
    const Helper saved = savedAurHelper();
    m_helper = helpers.contains(saved) ? saved : helpers.first();
    Logger::info(QString("Using %1 for AUR packages").arg(getHelperName()));
}

QList<PackageManager::Helper> PackageManager::availableAurHelpers() const {
    QList<Helper> helpers;
    if (!QStandardPaths::findExecutable("yay").isEmpty()) helpers << Helper::Yay;
    if (!QStandardPaths::findExecutable("paru").isEmpty()) helpers << Helper::Paru;
    return helpers;
}

PackageManager::Helper PackageManager::savedAurHelper() const {
    QSettings settings(kSettingsOrg, kSettingsApp);
    const QString name = settings.value(kAurHelperKey).toString();
    if (name == "yay") return Helper::Yay;
    if (name == "paru") return Helper::Paru;
    return Helper::Pacman;
}

void PackageManager::setSavedAurHelper(Helper helper) {
    QSettings settings(kSettingsOrg, kSettingsApp);
    if (helper == Helper::Pacman) {
        settings.remove(kAurHelperKey);   // "ask each time"
    } else {
        settings.setValue(kAurHelperKey, helperName(helper));
        setAurHelper(helper);
    }
}

void PackageManager::setAurHelper(Helper helper) {
    if (helper != Helper::Pacman && availableAurHelpers().contains(helper)) {
        m_helper = helper;
        Logger::info(QString("Using %1 for AUR packages").arg(getHelperName()));
    }
}

bool PackageManager::shouldAskForAurHelper() const {
    const auto helpers = availableAurHelpers();
    return helpers.size() > 1 && !helpers.contains(savedAurHelper());
}

QString PackageManager::helperName(Helper helper) {
    switch (helper) {
        case Helper::Yay: return "yay";
        case Helper::Paru: return "paru";
        case Helper::Pacman: return "pacman";
    }
    return "pacman";
}

QString PackageManager::getHelperName() const {
    return helperName(m_helper);
}

// Options that let yay/paru run without a terminal. They (and makepkg) must run as
// the normal user; they call pkexec themselves only for the steps that need root.
QStringList PackageManager::aurHelperArgs(const QStringList& args) const {
    if (m_helper == Helper::Paru) {
        return args + QStringList{
            "--noconfirm",
            "--sudo", "pkexec",
            "--skipreview",
            "--removemake",
        };
    }
    return args + QStringList{
        "--noconfirm",
        "--sudo", "pkexec",
        "--answerclean", "None",
        "--answerdiff", "None",
        "--answeredit", "None",
        "--removemake",
    };
}

void PackageManager::installPackage(const QString& packageName, const QString& repository) {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    Logger::info(QString("Installing package: %1 from %2").arg(packageName, repository.isEmpty() ? "default" : repository));
    emit operationStarted(QString("Installing %1...").arg(packageName));
    
    const bool isAUR = repository.compare("aur", Qt::CaseInsensitive) == 0;
    if (isAUR) {
        if (m_helper == Helper::Pacman) {
            emit operationError("Installing AUR packages needs yay or paru.");
            emit operationCompleted(false, "No AUR helper installed");
            return;
        }
        // AUR: build as the normal user (makepkg refuses to run as root)
        executeCommand(getHelperName(), aurHelperArgs({"-S", "--aur", packageName}));
    } else {
        // Official repos and chaotic-aur: pacman as root. --needed avoids reinstalling.
        executeCommand("pkexec", {"pacman", "-S", "--needed", "--noconfirm", packageName});
    }
}

void PackageManager::uninstallPackage(const QString& packageName, const QString& repository) {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    Logger::info(QString("Uninstalling package: %1 from %2").arg(packageName, repository.isEmpty() ? "default" : repository));
    emit operationStarted(QString("Uninstalling %1...").arg(packageName));
    
    // -Rns removes the package with the dependencies nothing else needs. Unlike the old
    // -Rdd it refuses to remove a package other installed packages still depend on,
    // instead of leaving them broken.
    executeCommand("pkexec", {"pacman", "-Rns", "--noconfirm", packageName});
}

void PackageManager::updatePackage(const QString& packageName, const QString& repository) {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    Logger::info(QString("Updating package: %1 from %2").arg(packageName, repository.isEmpty() ? "default" : repository));
    emit operationStarted(QString("Updating %1...").arg(packageName));
    
    const bool isAUR = repository.compare("aur", Qt::CaseInsensitive) == 0;
    if (isAUR && m_helper != Helper::Pacman) {
        executeCommand(getHelperName(), aurHelperArgs({"-S", "--aur", packageName}));
    } else {
        executeCommand("pkexec", {"pacman", "-S", "--noconfirm", packageName});
    }
}

void PackageManager::updateAllPackages() {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    Logger::info("Updating all packages");
    emit operationStarted("Updating all packages...");
    
    if (m_helper != Helper::Pacman) {
        // Repo packages and AUR packages in one go; the helper asks pkexec for root itself
        executeCommand(getHelperName(), aurHelperArgs({"-Syu"}));
    } else {
        executeCommand("pkexec", {"pacman", "-Syu", "--noconfirm"});
    }
}

void PackageManager::executeCommand(const QString& command, const QStringList& args) {
    if (m_process->state() != QProcess::NotRunning) {
        Logger::warning("Another operation is already running");
        emit operationError("Another operation is already in progress");
        return;
    }
    
    // Merge stdout and stderr so we capture all output
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    
    Logger::debug(QString("Executing: %1 %2").arg(command, args.join(" ")));
    
    // Emit the actual command being executed to the UI for visibility
    QString fullCommand = command + " " + args.join(" ");
    emit operationOutput(QString(">> Executing: %1\n").arg(fullCommand));
    
    m_process->start(command, args);
    
    // Check if process started successfully
    if (!m_process->waitForStarted(3000)) {
        QString error = QString("Failed to start process: %1").arg(m_process->errorString());
        Logger::error(error);
        emit operationError(error);
    }
}

void PackageManager::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    QString output = m_process->readAllStandardOutput();
    QString error = m_process->readAllStandardError();
    
    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        Logger::info("Operation completed successfully");
        emit operationCompleted(true, "Operation completed successfully");
    } else {
        Logger::error(QString("Operation failed with exit code %1").arg(exitCode));
        Logger::error(QString("Error output: %1").arg(error));
        emit operationCompleted(false, QString("Operation failed: %1").arg(error));
    }
}

void PackageManager::onProcessError(QProcess::ProcessError /*error*/) {
    QString errorString = m_process->errorString();
    Logger::error(QString("Process error: %1").arg(errorString));
    emit operationError(errorString);
}

void PackageManager::onProcessOutput() {
    // Since we merged channels, only read stdout (which includes stderr)
    QString output = m_process->readAll();
    if (!output.isEmpty()) {
        Logger::debug(QString("Process output: %1").arg(output.trimmed()));
        emit operationOutput(output);
    }
}

void PackageManager::cancelRunningOperation() {
    if (m_process && m_process->state() != QProcess::NotRunning) {
        Logger::warning("Killing running operation...");
        emit operationOutput("\n>>> Operation cancelled by user <<<\n");
        
        // When using pkexec, we need to kill the actual pacman/yay/paru process
        // not just the pkexec wrapper. Use pkill to terminate all package manager processes.
        QProcess killProcess;
        killProcess.start("pkexec", QStringList() << "bash" << "-c" 
                         << "pkill -TERM pacman; pkill -TERM yay; pkill -TERM paru");
        killProcess.waitForFinished(2000);
        
        // Also terminate the QProcess wrapper
        m_process->terminate();
        
        // Wait up to 3 seconds for graceful termination
        if (!m_process->waitForFinished(3000)) {
            // Force kill if still running
            Logger::warning("Process did not terminate gracefully, forcing kill...");
            killProcess.start("pkexec", QStringList() << "bash" << "-c" 
                             << "pkill -KILL pacman; pkill -KILL yay; pkill -KILL paru");
            killProcess.waitForFinished(2000);
            
            m_process->kill();
            m_process->waitForFinished(1000);
        }
        
        emit operationCompleted(false, "Operation cancelled by user");
        Logger::info("Operation cancelled successfully");
    } else {
        Logger::warning("No operation is currently running");
    }
}

bool PackageManager::isOperationRunning() const {
    return m_process && m_process->state() != QProcess::NotRunning;
}
