#ifndef PACKAGE_MANAGER_H
#define PACKAGE_MANAGER_H

#include <QObject>
#include <QString>
#include <QProcess>
#include <QList>
#include <memory>
#include <mutex>

/**
 * @brief Singleton class for managing package operations (install, uninstall, update).
 * 
 * Memory Management:
 * - m_process: Owned by std::unique_ptr for RAII-style cleanup and clear ownership
 * - Thread-safe via m_mutex for operation serialization
 */
class PackageManager : public QObject {
    Q_OBJECT
    
public:
    enum class Helper {
        Pacman,
        Yay,
        Paru
    };
    
    static PackageManager& instance();
    
    ~PackageManager() override;
    
    // Disable copy and move
    PackageManager(const PackageManager&) = delete;
    PackageManager& operator=(const PackageManager&) = delete;
    PackageManager(PackageManager&&) = delete;
    PackageManager& operator=(PackageManager&&) = delete;
    
    void installPackage(const QString& packageName, const QString& repository = QString());
    void uninstallPackage(const QString& packageName, const QString& repository = QString());
    void updatePackage(const QString& packageName, const QString& repository = QString());
    void updateAllPackages();
    void cancelRunningOperation();
    bool isOperationRunning() const;
    
    Helper getHelper() const { return m_helper; }
    QString getHelperName() const;
    
    // AUR helpers (yay, paru) found on this system, in a fixed order (yay first)
    QList<Helper> availableAurHelpers() const;
    // The helper the user chose to always use, or Pacman when they want to be asked
    Helper savedAurHelper() const;
    void setSavedAurHelper(Helper helper);
    // Use this helper for the next operations (does not save it)
    void setAurHelper(Helper helper);
    // True when more than one AUR helper is installed and the user chose to be asked
    bool shouldAskForAurHelper() const;
    static QString helperName(Helper helper);
    
signals:
    void operationStarted(const QString& message);
    void operationOutput(const QString& output);
    void operationCompleted(bool success, const QString& message);
    void operationError(const QString& error);
    
private:
    PackageManager();
    
    void detectHelper();
    QStringList aurHelperArgs(const QStringList& args) const;
    void executeCommand(const QString& command, const QStringList& args);
    
    Helper m_helper = Helper::Pacman;
    std::unique_ptr<QProcess> m_process;
    mutable std::mutex m_mutex;
    
private slots:
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);
    void onProcessOutput();
};

#endif // PACKAGE_MANAGER_H
