#ifndef BOXBOX_TESTS_API_TESTS_HPP
#define BOXBOX_TESTS_API_TESTS_HPP

/// Entry point for the race-config parser and the in-process API handler checks.

/// Checks run and checks failed, for test_main.cpp to add to its totals.
struct ApiTestTally {
    int checks = 0;
    int failures = 0;
};

/// Run every RaceConfig and ApiHandler check and return the counts.
ApiTestTally runApiTests();

#endif  // BOXBOX_TESTS_API_TESTS_HPP
