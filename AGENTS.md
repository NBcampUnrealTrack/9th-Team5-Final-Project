# UI development

- Build every new or updated UI screen, dialog, and reusable row as a Widget Blueprint (WBP). Keep the layout, spacing, and visual styles editable in UMG Designer. Use WBP class defaults for visual differences between states.
- Use Unreal's MVVM pattern. ViewModels own presentation state, validation, and user actions. Use `FieldNotify` for updates. Widgets render the state, forward input, and handle layout and focus.
- Bind C++ behavior to authored controls through `BindWidget` or `BindWidgetOptional`. Use WBP classes for dynamic list entries and dialogs. Wire the WBP assets into the normal runtime entry points.
