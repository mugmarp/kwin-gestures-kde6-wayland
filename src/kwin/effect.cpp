#include "effect.h"
#include "libgestures/yaml_convert.h"

#include <QDir>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(KWIN_GESTURES, "kwin_gestures", QtWarningMsg)

const QString configFile = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/kwingestures.yml";

Effect::Effect()
{
    qCDebug(KWIN_GESTURES) << "Effect constructor called";
    libgestures::Input::setImplementation(new KWinInput);
    libgestures::WindowInfoProvider::setImplementation(new KWinWindowInfoProvider);

#ifdef KWIN_6_2_OR_GREATER
    KWin::input()->installInputEventFilter(m_inputEventFilter.get());
#else
    KWin::input()->prependInputEventFilter(m_inputEventFilter.get());
#endif

    reconfigure(ReconfigureAll);

    if (!QFile::exists(configFile)) {
        qCDebug(KWIN_GESTURES) << "Config file does not exist, creating:" << configFile;
        QFile(configFile).open(QIODevice::WriteOnly);
        configureWatcher();
    } else {
        qCDebug(KWIN_GESTURES) << "Config file exists:" << configFile;
    }

    connect(&m_configFileWatcher, &QFileSystemWatcher::directoryChanged, this, &Effect::slotConfigDirectoryChanged);
    connect(&m_configFileWatcher, &QFileSystemWatcher::fileChanged, this, &Effect::slotConfigFileChanged);
}

Effect::~Effect()
{
    if (KWin::input()) {
        KWin::input()->uninstallInputEventFilter(m_inputEventFilter.get());
    }
}

void Effect::slotConfigFileChanged()
{
    if (!m_configFileWatcher.files().contains(configFile)) {
        m_configFileWatcher.addPath(configFile);
    }

    reconfigure(ReconfigureAll);
}

void Effect::slotConfigDirectoryChanged()
{
    if (!m_configFileWatcher.files().contains(configFile) && QFile::exists(configFile)) {
        m_configFileWatcher.addPath(configFile);
        reconfigure(ReconfigureAll);
    }
}

void Effect::reconfigure(ReconfigureFlags flags)
{
    Q_UNUSED(flags)

    qCDebug(KWIN_GESTURES) << "Reconfiguring effect...";

    try {
        qCDebug(KWIN_GESTURES) << "Loading config from:" << configFile;
        const auto config = YAML::LoadFile(configFile.toStdString());
        m_autoReload = config["autoreload"].as<bool>(true);
        qCDebug(KWIN_GESTURES) << "Auto-reload:" << m_autoReload;
        auto gestureRecognizer = config["touchpad"].as<std::shared_ptr<libgestures::GestureRecognizer>>();
        qCDebug(KWIN_GESTURES) << "Gesture recognizer loaded, gestures count:" << gestureRecognizer->gestures().size();

        // Set the gesture recognizer on all conditions for stateful gesture support
                for (const auto &gesture : gestureRecognizer->gestures()) {
                    qCDebug(KWIN_GESTURES) << "Gesture fingers:" << gesture->fingers();
                    for (const auto &condition : gesture->conditions()) {
                        qCDebug(KWIN_GESTURES) << "  Condition type:" << (int)condition->conditionType();
                        // Need to cast away const since setGestureRecognizer is not const
                        // This is safe because we're only setting a pointer that doesn't affect logical constness
                        const_cast<libgestures::Condition *>(condition.get())->setGestureRecognizer(gestureRecognizer.get());
                    }
                    // Also wire action-level conditions
                    for (const auto &action : gesture->actions()) {
                        for (const auto &condition : action->conditions()) {
                            qCDebug(KWIN_GESTURES) << "  Action condition type:" << (int)condition->conditionType();
                            const_cast<libgestures::Condition *>(condition.get())->setGestureRecognizer(gestureRecognizer.get());
                        }
                    }
                }

        m_inputEventFilter->setTouchpadGestureRecognizer(gestureRecognizer);
        qCDebug(KWIN_GESTURES) << "Gesture recognizer set on input filter";
    } catch (const YAML::Exception &e) {
        qCritical(KWIN_GESTURES).noquote() << QStringLiteral("Failed to load configuration: ") + QString::fromStdString(e.msg)
                + " (line " + QString::number(e.mark.line) + ", column " + QString::number(e.mark.column) + ")";
        return;
    }

    if (m_autoReload) {
        configureWatcher();
    } else {
        m_configFileWatcher.removePaths(m_configFileWatcher.files() + m_configFileWatcher.directories());
    }
}

void Effect::configureWatcher()
{
    m_configFileWatcher.addPath(configFile);
    m_configFileWatcher.addPath(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation));
}