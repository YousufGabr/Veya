wb_add_module(cloud
  SOURCES
    ClerkAuth.h ClerkAuth.cpp
    CloudService.h CloudService.cpp
    CredentialStore.h CredentialStore.cpp
    ExifStrip.h ExifStrip.cpp
    LinkStore.h LinkStore.cpp
    LiveAssetStore.h LiveAssetStore.cpp
    LiveClient.h LiveClient.cpp
    TransferManager.h TransferManager.cpp
    WsClient.h WsClient.cpp
    Install.cpp
  LIBS
    Qt6::Network
    advapi32
)
