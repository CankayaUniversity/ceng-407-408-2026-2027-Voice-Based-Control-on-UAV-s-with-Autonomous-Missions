#pragma once

#include "UnitTest.h"

class SttModelDownloaderTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testDefaultCatalogLoads();
    void _testLocalFileDownloadAndInstalledState();
    void _testUnknownModelIdSetsError();
};
