# The app's name, version, file extension and icon. Change them here only.
set(WB_APP_NAME "Whiteboard")
set(WB_APP_ID "Whiteboard")                 # folder names, registry, file type
set(WB_APP_VERSION "1.0.0")
set(WB_FILE_EXTENSION "wboard")
set(WB_ICON "${CMAKE_SOURCE_DIR}/assets/branding/app.ico")
set(WB_CLOUD_API_URL "https://whiteboard-api.ma7moud200600.workers.dev" CACHE STRING "Cloud API base URL (empty disables online features)")
set(WB_CLERK_ISSUER "https://healthy-urchin-7915.clerk.accounts.dev" CACHE STRING "Clerk issuer URL for OAuth PKCE")
set(WB_CLERK_CLIENT_ID "mDYffE2jYqJHxLnV" CACHE STRING "Clerk OAuth public client ID")
