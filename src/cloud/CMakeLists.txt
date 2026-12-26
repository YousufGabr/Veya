wb_add_module(cloud
  SOURCES
    ClerkAuth.h ClerkAuth.cpp
    CloudService.h CloudService.cpp
    CredentialStore.h CredentialStore.cpp
    ExifStrip.h ExifStrip.cpp
    LinkStore.h LinkStore.cpp
    TransferManager.h TransferManager.cpp
    Install.cpp
  LIBS
    Qt6::Network
    advapi32
)
