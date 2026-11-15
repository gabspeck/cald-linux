# learning-content Specification

## Purpose

Preserve CALD3's offline learning suite, including study documents and interactive grammar, vocabulary, picture, and examination practice.

## Requirements

### Requirement: Complete study page access
The application SHALL expose every source study-page topic and associated document in an integrated viewer supporting page navigation, zoom, printing, and working references to dictionary content where supplied.

#### Scenario: Read a study PDF
- **WHEN** the user selects a study topic containing a multi-page PDF
- **THEN** the document opens inside the application and the user can navigate, zoom, and print it offline

### Requirement: Complete exercise catalog
The application SHALL expose all bundled grammar, vocabulary, picture, FCE, CAE, CPE, IELTS, BEC Vantage, and BEC Higher exercises, preserving their menu organization, prompts, media, and instructions.

#### Scenario: Open any catalog item
- **WHEN** the user selects an exercise from any source category
- **THEN** its actual interactive content opens with all referenced resources, rather than a placeholder or static screenshot

### Requirement: Preserve exercise interaction families
The application SHALL support the interaction families used by the supplied exercise pages (single-choice, multiple-choice, select-box, text-entry, and picture word matching), including their supplied accepted answers. The original engine's click, word and sentence dictation, anagram, drag-and-drop, and hint types are out of scope because no supplied page uses them; the application MUST report a page that uses one rather than silently ignore it.

#### Scenario: Evaluate each interaction family
- **WHEN** the user enters a known correct and a known incorrect response in an exercise from each source interaction family
- **THEN** feedback and scoring follow the supplied answer rules, including source-supported alternate answers

#### Scenario: Unsupported interaction type
- **WHEN** an exercise page uses an interaction type outside the supported families
- **THEN** the application reports the unsupported type and does not present it as a working question

### Requirement: Exercise commands and learning links
The application SHALL preserve Check Answers, Show Answers, Clear, Show Me, More, Help, and print actions wherever offered by the source, along with lookup of selected exercise text.

#### Scenario: Reveal and reset an exercise
- **WHEN** the user checks answers, reveals the correct answers, and clears the exercise
- **THEN** feedback and correct answers are shown at the corresponding stages and the exercise returns to its unanswered state

#### Scenario: Continue practice
- **WHEN** the user activates More or Show Me on an exercise providing that action
- **THEN** the corresponding source-defined continuation or explanation opens
