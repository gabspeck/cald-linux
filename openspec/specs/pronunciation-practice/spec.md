# pronunciation-practice Specification

## Purpose

Let learners hear the supplied UK and US pronunciations and compare them with their own recorded speech using the desktop's audio devices.

## Requirements

### Requirement: Source pronunciation playback
The application SHALL play the supplied UK and US audio for the selected entry or sense, visibly distinguish the variants, and respect autoplay settings for UK, US, or off.

#### Scenario: Variant-specific playback
- **WHEN** the user activates an available US pronunciation
- **THEN** the matching US recording plays rather than another entry or variant

#### Scenario: Navigate with autoplay
- **WHEN** the user opens an entry with autoplay set to UK
- **THEN** its UK pronunciation plays if present, without overlapping prior playback

### Requirement: Pronunciation recording and comparison
The application SHALL provide Test controls for UK/US reference playback and Record, Stop, and Listen controls for the user's voice. Recording MUST start only after an explicit Record action and stop automatically after ten seconds or when the user presses Stop.

#### Scenario: Record and compare
- **WHEN** the user records speech, stops, and chooses Listen
- **THEN** the captured speech plays and the reference pronunciation remains available for comparison

### Requirement: Recoverable audio failures
The application SHALL explain missing source audio, unavailable audio devices, and denied microphone access without disabling dictionary use or leaving capture active after its recording view closes.

#### Scenario: No microphone
- **WHEN** recording is requested without an available microphone
- **THEN** the application explains the failure, permits retry after device changes, and leaves reference playback and lookup usable
