#pragma once
#include "ui-pages-fixtures.h"

class UiPages : public QObject {
    Q_OBJECT
    QUrl feedbackUrl;
public slots:
    void captureFeedback(const QUrl& url) { feedbackUrl = url; }
private slots:
    void diagnosticsControls();
    void repeatedLaunchActivatesOnlyTheOwner();
    void initTestCase();
    void continuationDuringNestedEventLoop();
    void continuationAfterDeferredCleanup();
    void streamAndQuitActivateWithoutLegacyToolbar();
    void lifecycleBackoffAndFailureDoNotShowShell();
    void reconnectDelayCanBeCancelled();
    void controlCenterDoesNotReplaceActiveSession();
    void controlCenterSurvivesTransportContinuation();
    void desktopShortcut_data();
    void desktopShortcut();
    void browserPairingRemovalKeepsOtherBrowsersAndReportsFailure();
    void pagesLoadWithoutChangingAccessOrSettings();
    void clientOnlyBindingPageDoesNotAdvertiseSharing();
    void themeFollowsSystemAndAllowsIndependentOverrides();
    void deviceSettingsDoNotDuplicateAddressEditing();
    void deviceSettingsAreSeparate();
    void managedSessionNavigation();
    void navigationAndDeviceIdentity_data();
    void navigationAndDeviceIdentity();
    void shortcutSettingSharesOneRowWithIndependentControls();
    void customShortcutDialogRecordsCancelsAndResets();
    void shortcutChooserSupportsKeyboardAndSmallWindows();
    void commonLanguagesRetranslateSettings();
    void bundledManualIncludesDesktopFeaturesInChineseAndEnglish();
    void tailscaleDialogRendersAndValidatesWithoutWarnings();
};
