#pragma once

#include "UnitTest.h"

class VoiceCommandLayersTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testPttShortcutHandler();
    void _testConfirmationQueue();
    void _testVoiceCommandExecutor();
    void _testSttServiceWorkerIsolation();
    void _testNluServiceWorkerIsolation();
};
