# Panda Chromium kernel

This is the maintained Panda fork, based on upstream tag 148.0.7778.215
(13b89eae304123f0710f2d33fd0816a2f61d7ffc). Keep upstream history and licenses.
Panda changes live in panda/ and patches/extra/panda/; append patches/series.
Chromium/BoringSSL C++ conventions are external naming contracts; Panda JSON
configuration fields are camelCase. Do not change certificate verification.
Validate command propagation into the out-of-process Network Service as well as
the SSL socket. Never label a patch check or component test as a full browser
build or server-observed end-to-end validation. Do not push without authorization.
