# Spec Delta

## REMOVED Requirements

### Requirement: Non-destructive legacy import
**Reason**: The user removed original Windows CALD3 profile import from the rewrite scope. Native lists, notes, history and preferences remain supported.
**Migration**: No original-profile conversion is provided. Existing native personal data remains available; original Windows profile files are left untouched. Remove the import command, preview and conversion workflow from the C++ application.
