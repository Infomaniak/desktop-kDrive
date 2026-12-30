if(APPLE)
    project(testsyncengine LANGUAGES C CXX OBJC OBJCXX)
else()
    project(testsyncengine LANGUAGES C CXX)
endif()

find_package(Poco 1.15.2 REQUIRED Foundation)
find_package(log4cplus 2.1.2 REQUIRED)

set(testsyncengine_NAME ${APPLICATION_NAME}_test_syncengine)

set(testsyncengine_SRCS
        # Utility
        ../test.cpp
        test.cpp
        testbasewithparmsdb.h testbasewithparmsdb.cpp
        ../test_utility/testhelpers.h ../test_utility/testhelpers.cpp ../test_utility/testhelpers_requests.h ../test_utility/testhelpers_requests.cpp
        ../test_utility/iohelpertestutilities.h ../test_utility/iohelpertestutilities.cpp
        ../test_utility/timeouthelper.h ../test_utility/timeouthelper.cpp
        ../test_utility/testbase.h
        ../test_utility/localtemporarydirectory.h ../test_utility/localtemporarydirectory.cpp
        ../test_utility/remotetemporarydirectory.h ../test_utility/remotetemporarydirectory.cpp
        ../test_utility/dataextractor.h ../test_utility/dataextractor.cpp
        # Mocks
        ../mocks/libsyncengine/vfs/mockvfs.h
        ../mocks/libsyncengine/jobs/network/API_v2/mockloguploadjob.h
        ../mocks/mockkeychainstorage.h ../mocks/mockkeychainstorage.cpp
        ../test_classes/syncpaltest.h
        ../test_classes/testsituationgenerator.h ../test_classes/testsituationgenerator.cpp
        # SyncpalTestHelper
        ../syncpal_test_helper/syncpaltesthelper.h ../syncpal_test_helper/syncpaltesthelper.cpp
        ../syncpal_test_helper/initialsituationsetter.h ../syncpal_test_helper/initialsituationsetter.cpp
        ../syncpal_test_helper/operationsexecutor.h ../syncpal_test_helper/operationsexecutor.cpp
        ../syncpal_test_helper/situationcomparator.h ../syncpal_test_helper/situationcomparator.cpp
        # Database
        db/testsyncdb.h db/testsyncdb.cpp
        # Jobs
        jobs/testabstractjob.h jobs/testabstractjob.cpp
        jobs/testsyncjobmanagersingleton.h jobs/testsyncjobmanagersingleton.cpp
        ## Network jobs
        jobs/network/testremotesnapshotitemhandler.h jobs/network/testremotesnapshotitemhandler.cpp
        jobs/network/testnetworkjobs.h jobs/network/testnetworkjobs.cpp
        jobs/network/testabstractnetworkjob.h jobs/network/testabstractnetworkjob.cpp
        jobs/network/testdirectdownloadjob.h jobs/network/testdirectdownloadjob.cpp
        jobs/network/kDrive_API/testapitranslator.h jobs/network/kDrive_API/testapitranslator.cpp
        jobs/network/kDrive_API/testdownloadjob.h jobs/network/kDrive_API/testdownloadjob.cpp
        jobs/network/kDrive_API/testloguploadjob.h jobs/network/kDrive_API/testloguploadjob.cpp
        jobs/network/kDrive_API/testsearchjob.h jobs/network/kDrive_API/testsearchjob.cpp
        jobs/network/kDrive_API/testgetmysharedfilesjob.h jobs/network/kDrive_API/testgetmysharedfilesjob.cpp
        jobs/network/kDrive_API/upload/testuploadjob.h jobs/network/kDrive_API/upload/testuploadjob.cpp
        ## Local jobs
        jobs/local/testlocaljobs.h jobs/local/testlocaljobs.cpp
        # Update Detection
        ## File System Observer
        update_detection/file_system_observer/testremotefilesystemobserverworker.h update_detection/file_system_observer/testremotefilesystemobserverworker.cpp
        update_detection/file_system_observer/testlocalfilesystemobserverworker.h update_detection/file_system_observer/testlocalfilesystemobserverworker.cpp
        update_detection/file_system_observer/testsnapshot.h update_detection/file_system_observer/testsnapshot.cpp
        update_detection/file_system_observer/testcomputefsoperationworker.h update_detection/file_system_observer/testcomputefsoperationworker.cpp
        update_detection/file_system_observer/testfsoperation.h update_detection/file_system_observer/testfsoperation.cpp
        update_detection/file_system_observer/testfsoperationset.h update_detection/file_system_observer/testfsoperationset.cpp
        ## Update Detector
        update_detection/update_detector/testupdatetree.h update_detection/update_detector/testupdatetree.cpp
        update_detection/update_detector/testupdatetreeworker.h update_detection/update_detector/testupdatetreeworker.cpp
        update_detection/update_detector/testnode.h update_detection/update_detector/testnode.cpp
        update_detection/update_detector/benchupdatetreeworker.h update_detection/update_detector/benchupdatetreeworker.cpp
        # Reconciliation
        reconciliation/testsyncoperation.h reconciliation/testsyncoperation.cpp
        ## Platform Inconsistency Checker
        reconciliation/platform_inconsistency_checker/testplatforminconsistencycheckerworker.h reconciliation/platform_inconsistency_checker/testplatforminconsistencycheckerworker.cpp
        ## Conflict Finder
        reconciliation/conflict_finder/testconflictfinderworker.h reconciliation/conflict_finder/testconflictfinderworker.cpp
        ## Conflict Resolver
        reconciliation/conflict_resolver/testconflictresolverworker.h reconciliation/conflict_resolver/testconflictresolverworker.cpp
        ## Operation generator
        reconciliation/operation_generator/testoperationgeneratorworker.h reconciliation/operation_generator/testoperationgeneratorworker.cpp
        # Propagation
        propagation/operation_sorter/testoperationsorterworker.h propagation/operation_sorter/testoperationsorterworker.cpp
        propagation/executor/testexecutorworker.h propagation/executor/testexecutorworker.cpp
        propagation/executor/testfilerescuer.h propagation/executor/testfilerescuer.cpp
        integration/testintegration.h integration/testintegration.cpp
        integration/testintegration_basics.cpp
        integration/testintegration_conflicts.cpp
        integration/testintegration_conflictresolver.cpp
        integration/testintegration_nodeid_reuse.cpp
        integration/testintegration_restart.cpp
        # SyncPal
        syncpal/testsyncpal.h syncpal/testsyncpal.cpp
        syncpal/testvirtualfilescleaner.h syncpal/testvirtualfilescleaner.cpp
        syncpal/testsyncpalworker.h syncpal/testsyncpalworker.cpp
        syncpal/testoperationprocessor.h syncpal/testoperationprocessor.cpp
        syncpal/testconflictingfilescorrector.h syncpal/testconflictingfilescorrector.cpp
        # Requests
        requests/testexclusiontemplatecache.h requests/testexclusiontemplatecache.cpp
        requests/testsyncnodecache.h requests/testsyncnodecache.cpp

        benchmark/benchmarkparalleljobs.h benchmark/benchmarkparalleljobs.cpp
)

if(APPLE)
    list(APPEND testsyncengine_SRCS update_detection/file_system_observer/testfolderwatchermac.h update_detection/file_system_observer/testfolderwatchermac.cpp ../test_utility/testhelpers_mac.cpp)
elseif(UNIX)
    list(APPEND testsyncengine_SRCS update_detection/file_system_observer/testfolderwatcherlinux.h update_detection/file_system_observer/testfolderwatcherlinux.cpp ../test_utility/testhelpers_linux.cpp)
elseif (WIN32)
    list(APPEND testsyncengine_SRCS update_detection/file_system_observer/testfolderwatcherwin.h update_detection/file_system_observer/testfolderwatcherwin.cpp ../test_utility/testhelpers_win.cpp)
endif()

if(WIN32)
    include_directories("C:/Program Files (x86)/cppunit/include")
endif()

add_executable(${testsyncengine_NAME} ${testsyncengine_SRCS})

# Precompiled headers
set(PC_HEADER_FILES
    # std c++
    "$<$<COMPILE_LANGUAGE:CXX>:<memory$<ANGLE-R>>"
)

target_precompile_headers(${testsyncengine_NAME} PRIVATE ${PC_HEADER_FILES})

set_target_properties(${testsyncengine_NAME} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${BIN_OUTPUT_DIRECTORY})

target_link_libraries(${testsyncengine_NAME}
        ${libsyncengine_NAME}
)

if(WIN32)
    target_link_libraries(${testsyncengine_NAME}
        debug
        "C:/Program Files (x86)/cppunit/lib/cppunitd_dll.lib"
        optimized
        "C:/Program Files (x86)/cppunit/lib/cppunit_dll.lib")
elseif(APPLE)
    target_link_libraries(${testsyncengine_NAME}
            cppunit::cppunit)
else()
    target_link_libraries(${testsyncengine_NAME}
            "/usr/local/lib/libcppunit.so")
endif ()
