#pragma once

#include "UnitTest.h"

class GlinerTokenizerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testUnigramViterbiAndTurkishUtf8();
    void _testTurkishNormalizerDottedDotlessI();
    void _testExactCharacterOffsetTracking();
    void _testSpecialControlTokenPreservation();
    void _testSchemaPromptIndexAlignment();
    void _testWordPieceFallback();
    void _testBpeFallback();
    void _testInvalidAndMissingJsonErrorHandling();
    void _testOptionalRealTokenizerParity();
};
