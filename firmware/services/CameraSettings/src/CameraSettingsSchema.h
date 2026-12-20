/*
 * CameraSettingsSchema.h — the machine-readable settings schema.
 *
 * ONE JOB
 * -------
 * Publish what the settings keys are, what they accept and what they default
 * to, so a client can build a form or validate input without hard-coding our
 * constants. ApiHTTP serves this from GET /camera/params; ApiBLE serves the
 * same document from CA05.
 *
 * WHY IT IS GENERATED, NOT WRITTEN
 * --------------------------------
 * The document is built from CameraSettings' own constants and defaults, so
 * it cannot describe a range the firmware does not enforce. If you change a
 * limit in CameraSettings.h, this document changes with it.
 *
 * SHAPE
 * -----
 *   {
 *     "size":   {"type":"enum","values":["96x96",...],"def":"qvga"},
 *     "quality":{"min":0,"max":63,"def":20},
 *     "vflip":  {"type":"bool","def":false},
 *     "wb":     {"type":"enum","values":["auto",...],"def":"auto"}
 *   }
 */

#pragma once

#include <Arduino.h>

class CameraSettingsSchema {
public:
    /* The whole schema as one JSON object string. */
    static String paramsJson();
};
