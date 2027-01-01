# The app's name, version, file extension and icon. Change them here only.
set(WB_APP_NAME "Veya")
# Not shown anywhere. Settings, backups, the sign-in and the file type are kept under it, so it must stay as it is even
# when the app gets another name.
set(WB_APP_ID "Whiteboard")
set(WB_FOLDER_NAME "Veya")                  # of the boards, in the documents
set(WB_OLD_FOLDER_NAME "Whiteboards")       # their folder in earlier versions; boards in it move to the new one
set(WB_APP_VERSION "1.0.0" CACHE STRING "Application version")
set(WB_FILE_EXTENSION "wboard")
set(WB_ICON "${CMAKE_SOURCE_DIR}/assets/branding/app.ico")
set(WB_CLOUD_API_URL "https://whiteboard-api.ma7moud200600.workers.dev" CACHE STRING "Cloud API base URL (empty disables online features)")
set(WB_CLERK_ISSUER "https://healthy-urchin-7915.clerk.accounts.dev" CACHE STRING "Clerk issuer URL for OAuth PKCE")
set(WB_CLERK_CLIENT_ID "mDYffE2jYqJHxLnV" CACHE STRING "Clerk OAuth public client ID")
set(WB_UPDATE_MANIFEST_URL "https://github.com/YousufGabr/Whiteboard/releases/latest/download/latest.json" CACHE STRING "Update manifest URL (empty disables update checks)")
