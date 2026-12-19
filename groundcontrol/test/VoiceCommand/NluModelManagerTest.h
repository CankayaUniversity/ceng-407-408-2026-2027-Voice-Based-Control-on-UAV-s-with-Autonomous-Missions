#pragma once

#include "UnitTest.h"

class NluModelManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testDiscoveryAndBuiltInFallback();
    void _testFactPersistenceAndSync();
    void _testCurrentResolvedConfig();
};
