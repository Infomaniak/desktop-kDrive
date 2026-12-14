/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "testincludes.h"

#include "test_utility/testhelpers.h"

#include "libcommon/log/sentry/handler.h"
#include "libcommon/utility/utility.h"

#include "libcommonserver/log/log.h"

#include <log4cplus/initializer.h>

#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

int32_t runTestSuite(const std::string &logFileName, const std::span<char *const> args) {
    /* initialize random seed: */
    srand(static_cast<unsigned int>(time(NULL)));

    // Enable sentry only if the environment variable KDRIVE_SENTRY_ENVIRONMENT is set.
    bool isSentryEnvSet = false;
    (void) KDC::CommonUtility::envVarValue("KDRIVE_SENTRY_ENVIRONMENT", isSentryEnvSet);
    if (isSentryEnvSet) {
        KDC::sentry::Handler::init(KDC::AppType::Test);
    } else {
        KDC::sentry::Handler::init(KDC::AppType::None); // Disable Sentry.
    }

    // Setup log4cplus
    log4cplus::Initializer initializer;
    std::time_t now = std::time(nullptr);
    std::tm tm = *std::localtime(&now);
    std::ostringstream woss;
    woss << std::put_time(&tm, "%Y%m%d_%H%M");
    const auto logDirectoryPath = KDC::testhelpers::logDirectoryPath();
    const KDC::SyncPath logFilePath = logDirectoryPath / (woss.str() + logFileName);
    KDC::Log::instance(Path2WStr(logFilePath));

    if (KDC::testhelpers::isExtendedTest(false)) {
        std::cout << "Running extended tests." << std::endl;
        LOG_INFO(KDC::Log::instance()->getLogger(), "Running extended tests.");
    }

#if defined(KD_LINUX)
    if (!KDC::testhelpers::hasTrashInfo()) KDC::testhelpers::createTrashInfo();
#endif

    // Informs test-listener about testresults
    CPPUNIT_NS::TestResult testresult;

    // Register listener for collecting the test-results
    CPPUNIT_NS::TestResultCollector collectedresults;
    testresult.addListener(&collectedresults);

    // Register listener for per-test progress output
    CPPUNIT_NS::BriefTestProgressListener progress;
    testresult.addListener(&progress);

    // Insert test-suite at test-runner by registry
    CPPUNIT_NS::TestRunner testrunner;

    // Run a single suite when "--suite=<TestSuiteName>" is passed, e.g. "--suite=TestLocalJobs" or
    // "--suite=KDC::TestLocalJobs". Run every registered suite otherwise.
    constexpr std::string_view suiteOptionPrefix = "--suite=";
    std::string_view suiteName;
    for (const char *const arg: args) {
        if (const std::string_view argView = arg; argView.starts_with(suiteOptionPrefix)) {
            suiteName = argView.substr(suiteOptionPrefix.size());
        }
    }

    // Give the runner ownership of the complete test tree: the fixture instances of the registered tests are
    // created when the tree is built and hold resources (e.g. temporary directories) that their destructors
    // must release, including for the suites that are not selected by the --suite option. The runner deletes
    // the tree in its destructor, on every code path below.
    CPPUNIT_NS::Test *const allTests = CPPUNIT_NS::TestFactoryRegistry::getRegistry().makeTest();
    testrunner.addTest(allTests);

    if (suiteName.empty()) {
        testrunner.run(testresult, testPath);
    } else {
        const auto *allTestsSuite = dynamic_cast<const CPPUNIT_NS::TestSuite *>(allTests);
        if (!allTestsSuite) {
            std::cerr << "Unable to enumerate the registered test suites." << std::endl;
            return 2;
        }

        // Resolve the requested suite to its test path: the runner keeps the ownership of the complete tree
        // and runs only the selected suite, so that the fixtures of the unselected suites are still released.
        std::string selectedSuiteName;
        for (CPPUNIT_NS::Test *childTest: allTestsSuite->getTests()) {
            if (const std::string childTestName = childTest->getName();
                childTestName == suiteName || childTestName == "KDC::" + std::string(suiteName)) {
                selectedSuiteName = childTestName;
                break;
            }
        }
        if (selectedSuiteName.empty()) {
            std::cerr << "Unable to run test suite: " << suiteName << ". Registered suites are:" << std::endl;
            for (CPPUNIT_NS::Test *childTest: allTestsSuite->getTests()) {
                std::cerr << "\t" << childTest->getName() << std::endl;
            }
            return 2;
        }

        try {
            testrunner.run(testresult, selectedSuiteName);
        } catch (const std::invalid_argument &exception) {
            std::cerr << "Unable to run test suite " << selectedSuiteName << ": " << exception.what() << std::endl;
            return 2;
        }
    }

    // Output results in compiler-format
    CPPUNIT_NS::CompilerOutputter compileroutputter(&collectedresults, std::cerr);
    compileroutputter.write();

    // Return 0 if tests were successful
    return collectedresults.wasSuccessful() ? 0 : 1;
}
