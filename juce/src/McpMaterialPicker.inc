        if (in(name, "native_material_picker native_material_candidates native_material_action editor_review_material"))
        {
            if (str(args, "document_id") != mcp->document) return fail("STALE_DOCUMENT");
            const bool list = name == "native_material_candidates";
            const bool act = name == "native_material_action";
            if (!list && (closingUI || sourceEditActive || exportBlocksProjectEdits() || importInProgress
                || projectRegistrationOperation || communityDatasetImportBlocksProjectEdits() || diffSingerBusy))
                return fail("EDITOR_BUSY: finish the current edit first");

            if (list || act)
            {
                const auto action = list ? juce::String("list") : str(args, "action");
                if (act && !in(action, "audition choose close")) return fail("Unknown material action");
                juce::String error;
                const auto response = liveMaterialChoice(action, args, error);
                return error.isEmpty() ? ok(response) : fail(error);
            }

            const auto id = str(args, "note_id");
            const bool review = name == "editor_review_material";
            if (!review && pianoRoll.selectedNoteIds() != std::vector<juce::String>{id})
                return fail("Select exactly this one tuning note first");
            juce::String query;
            if (const auto error = live_picker::validateTarget(*project.readSnapshot(), args, review, query);
                error.isNotEmpty()) return fail(error);
            if (review && backgroundOnly)
                return fail("FOREGROUND_REQUIRED: manual review opens a window. Use native_material_picker for background search");
            dismissIdleBackgroundPicker();
            if (materialInputSession) return fail("EDITOR_BUSY: close the previous material picker");
            // Tag only this launch and its subsequent asynchronous result refresh.
            liveMaterialPicker = {};
            liveMaterialPicker.serial = materialInputSerial + 1;
            showMaterialPronunciationInput(MaterialInputAction::replace, id, query, backgroundOnly);
            if (!materialInputSession) return fail("Unable to start material review");
            if (review)
            {
                auto response = obj();
                put(response, "note_id", id);
                put(response, "state", "review_requested");
                put(response, "committed", false);
                return ok(response);
            }
            juce::String error;
            const auto response = liveMaterialChoice("open", args, error);
            return error.isEmpty() ? ok(response) : fail(error);
        }
