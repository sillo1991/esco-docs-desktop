#include "accountconfiguredwizardpage.h"

#include "gui/fonticonmessagebox.h"
#include "libsync/vfs/vfs.h"
#include "ui_accountconfiguredwizardpage.h"

#include "libsync/theme.h"
#include "resources/fonticon.h"


#include <QDir>
#include <QFileDialog>

#ifdef BUILD_FOR_APP_STORE
#include "gui/macsandbox.h"
#endif


namespace OCC::Wizard {

AccountConfiguredWizardPage::AccountConfiguredWizardPage(const QString &defaultSyncTargetDir, const QString &userChosenSyncTargetDir)
    : _ui(new ::Ui::AccountConfiguredWizardPage)
{
    _ui->setupUi(this);

    // by default, sync everything to an automatically chosen directory, VFS use depends on the OS
    // the defaults are provided by the controller
    _ui->localDirectoryLineEdit->setText(QDir::toNativeSeparators(userChosenSyncTargetDir));
    _ui->syncEverythingRadioButton->setChecked(true);

    // just adjusting the visibility should be sufficient for these branding options
    if (Theme::instance()->wizardSkipAdvancedPage()) {
        _ui->advancedConfigGroupBox->setVisible(false);
    }

    connect(_ui->chooseLocalDirectoryButton, &QToolButton::clicked, this, [this]() {
#ifdef BUILD_FOR_APP_STORE
        // la finestra di sistema (NSOpenPanel) dà al programma in sandbox l'accesso alla cartella scelta
        auto dialog = new QFileDialog(this, tr("Scegli dove mettere la cartella ESCO Docs"), MacSandbox::realHomePath());
#else
        auto dialog = new QFileDialog(this, tr("Select the local folder"), _ui->localDirectoryLineEdit->text());
#endif
        dialog->setFileMode(QFileDialog::Directory);
        dialog->setOption(QFileDialog::ShowDirsOnly);

        connect(dialog, &QFileDialog::fileSelected, this, [this](const QString &chosen) {
            // the directory chooser should guarantee that the directory exists
            Q_ASSERT(QDir(chosen).exists());
#ifdef BUILD_FOR_APP_STORE
            QString bookmarkError;
            if (!MacSandbox::rememberChosenFolder(chosen, &bookmarkError)) {
                auto *box = new FontIconMessageBox({Resources::FontIcon::DefaultGlyphes::Warning}, tr("Sync location not supported"),
                    tr("ESCO Docs non riesce a ricordare la cartella scelta: %1").arg(bookmarkError), QMessageBox::Ok, this);
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->open();
                return;
            }
            const QString directory = MacSandbox::syncRootInside(chosen, Theme::instance()->appNameGUI());
            if (!QDir().mkpath(directory)) {
                auto *box = new FontIconMessageBox({Resources::FontIcon::DefaultGlyphes::Warning}, tr("Sync location not supported"),
                    tr("Impossibile creare la cartella %1").arg(QDir::toNativeSeparators(directory)), QMessageBox::Ok, this);
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->open();
                return;
            }
#else
            const QString &directory = chosen;
#endif

            if (auto result = VfsPluginManager::instance().prepare(directory, {}, VfsPluginManager::instance().bestAvailableVfsMode()); !result) {
                auto *box = new FontIconMessageBox(
                    {Resources::FontIcon::DefaultGlyphes::Warning}, tr("Sync location not supported"), result.error(), QMessageBox::Ok, this);
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->open();
                return;
            }

            _ui->localDirectoryLineEdit->setText(QDir::toNativeSeparators(directory));
        });
        dialog->open();
    });

    connect(_ui->advancedConfigGroupBox, &QGroupBox::toggled, this, [this](bool enabled) {
        // layouts cannot be hidden, therefore we use a plain widget within the group box to "house" the contained widgets
        _ui->advancedConfigGroupBoxContentWidget->setVisible(enabled);
    });

    // for selective sync, we run the folder wizard right after this wizard, thus don't have to specify a local directory
    connect(_ui->configureSyncManuallyRadioButton, &QRadioButton::toggled, this, [this](bool checked) { _ui->localDirectoryGroupBox->setEnabled(!checked); });

    // toggle once to have the according handlers set up the initial UI state
    _ui->advancedConfigGroupBox->setChecked(true);
    _ui->advancedConfigGroupBox->setChecked(false);

    // allows resetting local directory to default value once changed
    _ui->resetLocalDirectoryButton->setIcon(Resources::FontIcon(u''));
    _ui->chooseLocalDirectoryButton->setIcon(Resources::FontIcon(u''));
    auto enableResetLocalDirectoryButton = [this, defaultSyncTargetDir]() {
        return _ui->localDirectoryLineEdit->text() != QDir::toNativeSeparators(defaultSyncTargetDir);
    };
    _ui->resetLocalDirectoryButton->setEnabled(enableResetLocalDirectoryButton());
    connect(_ui->localDirectoryLineEdit, &QLineEdit::textChanged, this,
        [this, enableResetLocalDirectoryButton]() { _ui->resetLocalDirectoryButton->setEnabled(enableResetLocalDirectoryButton()); });
    connect(_ui->resetLocalDirectoryButton, &QToolButton::clicked, this,
        [this, defaultSyncTargetDir]() { _ui->localDirectoryLineEdit->setText(QDir::toNativeSeparators(defaultSyncTargetDir)); });

#ifdef BUILD_FOR_APP_STORE
    // in sandbox la cartella si sceglie solo dalla finestra di sistema: niente percorso scritto a mano, niente valore
    // predefinito (sarebbe nel contenitore del programma, nascosto all'utente), niente configurazione manuale
    _ui->advancedConfigGroupBox->setVisible(true);
    _ui->advancedConfigGroupBox->setChecked(true);
    _ui->configureSyncManuallyRadioButton->setVisible(false);
    _ui->resetLocalDirectoryButton->setVisible(false);
    _ui->localDirectoryLineEdit->setReadOnly(true);
    _ui->localDirectoryLineEdit->setPlaceholderText(tr("Scegli la cartella con il pulsante qui accanto"));
    _ui->chooseLocalDownloadDirectoryLabel->setText(
        tr("Scegli dove mettere la cartella ESCO Docs (di solito la tua cartella Inizio). Se scegli una cartella non vuota, ESCO Docs crea "
           "dentro la cartella «ESCO Docs»."));
    _ui->chooseLocalDownloadDirectoryLabel->setWordWrap(true);
    if (!MacSandbox::isUserChosenFolder(userChosenSyncTargetDir)) {
        _ui->localDirectoryLineEdit->clear();
    }
#endif
}


AccountConfiguredWizardPage::~AccountConfiguredWizardPage() noexcept
{
    delete _ui;
}

QString AccountConfiguredWizardPage::syncTargetDir() const
{
    return QDir::toNativeSeparators(_ui->localDirectoryLineEdit->text());
}

SyncMode AccountConfiguredWizardPage::syncMode() const
{
    if (_ui->syncEverythingRadioButton->isChecked()) {
        if (VfsPluginManager::instance().bestAvailableVfsMode() != Vfs::Mode::Off) {
            return SyncMode::UseVfs;
        }
        return SyncMode::SyncEverything;
    }
    if (_ui->configureSyncManuallyRadioButton->isChecked()) {
        return SyncMode::ConfigureUsingFolderWizard;
    }
    Q_UNREACHABLE();
}

bool AccountConfiguredWizardPage::validateInput() const
{
    // nothing to validate here
    return true;
}

void AccountConfiguredWizardPage::setShowAdvancedSettings(bool showAdvancedSettings)
{
    _ui->advancedConfigGroupBox->setChecked(showAdvancedSettings);
}
}
