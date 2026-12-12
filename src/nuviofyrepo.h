// Casa (2026-12-13): the public repository of Nuviofy, in one place: the update check, the
// contact address of the User-Agent, the QR of the empty Home and the files fetched from the
// tag of the running version (missing art, Arabic font).
#ifndef NV_NUVIOFYREPO_H
#define NV_NUVIOFYREPO_H

#define NV_REPO_SLUG "jyan1992/nuviofy"
#define NV_REPO_URL  "https://github.com/" NV_REPO_SLUG
// Followed by "<version>/<path in the repository>".
#ifdef NV_NUVIOFY
#define NV_REPO_RAW_TAG "https://raw.githubusercontent.com/" NV_REPO_SLUG "/v"
#else
#define NV_REPO_RAW_TAG "https://raw.githubusercontent.com/iqui27/nuvio-native-legacy/v"
#endif

#endif
