
// sar_controller.h

#ifndef SAR_CONTROLLER_H
#define SAR_CONTROLLER_H

#include <stdint.h>

struct SarController
{
    enum State
    {
        PREPARE,
        ACQUIRE,
        RELEASE_TOP,
        CONVERSION_SETTLE,
        TRIAL_SETTLE,
        RESTORE_SETTLE
    };

    enum Channel
    {
        INPUT_VOLTAGE = 0,
        INPUT_CURRENT = 1,
        OUTPUT_VOLTAGE = 2
    };

    // Starting timing settings, in microseconds.
    static double prepareUs()    { return 20.0;  }
    static double acquireUs()    { return 200.0; }
    static double topReleaseUs() { return 2.0;   }
    static double conversionUs() { return 10.0;  }
    static double trialUs()      { return 10.0;  }
    static double restoreUs()    { return 10.0;  }

    // Comparator + = VCM, comparator - = CDAC top plate.
    static bool keepWhenCmpHigh() { return false; }

    // Switch-control outputs.
    bool muxClk;
    bool ioClk;
    bool cmClk;
    bool iCtrl;
    uint8_t dacBits;

    // Completed results (internally stored).
    uint8_t inputVoltageCode;
    uint8_t inputCurrentCode;
    uint8_t outputVoltageCode;

    uint8_t lastCode;
    Channel lastChannel;
    uint32_t conversionCount;

    // Internal state.
    bool initialized;
    Channel channel;
    State state;

    int bitIndex;
    uint8_t acceptedCode;
    double deadlineUs;

    void applyChannelSelection()
    {
        switch (channel)
        {
            case INPUT_VOLTAGE:
                ioClk = true;
                muxClk = true;
                break;

            case INPUT_CURRENT:
                ioClk = true;
                muxClk = false;
                break;

            case OUTPUT_VOLTAGE:
                ioClk = false;

                // Don't-care for channel selection,
                // but drive a definite logic level.
                muxClk = false;
                break;

            default:
                channel = INPUT_VOLTAGE;
                ioClk = true;
                muxClk = true;
                break;
        }
    }

    void advanceChannel()
    {
        switch (channel)
        {
            case INPUT_VOLTAGE:
                channel = INPUT_VOLTAGE;
                break;

            case INPUT_CURRENT:
                channel = INPUT_VOLTAGE;
                break;

            case OUTPUT_VOLTAGE:
            default:
                channel = INPUT_VOLTAGE;
                break;
        }

        applyChannelSelection();
    }

    void reset(double nowUs)
    {
        initialized = true;

        channel = INPUT_VOLTAGE;
        applyChannelSelection();

        cmClk = true;
        iCtrl = true;
        dacBits = 0;

        inputVoltageCode = 0;
        inputCurrentCode = 0;
        outputVoltageCode = 0;

        lastCode = 0;
        lastChannel = INPUT_VOLTAGE;
        conversionCount = 0;

        bitIndex = 7;
        acceptedCode = 0;

        state = PREPARE;
        deadlineUs = nowUs + prepareUs();
    }

    void startTrial(double nowUs)
    {
        dacBits = (uint8_t)(
            acceptedCode | (uint8_t)(1u << bitIndex)
        );

        state = TRIAL_SETTLE;
        deadlineUs = nowUs + trialUs();
    }

    void finishConversion(double nowUs)
    {
        // Store the result before advancing the channel.
        lastCode = acceptedCode;
        lastChannel = channel;

        switch (channel)
        {
            case INPUT_VOLTAGE:
                inputVoltageCode = acceptedCode;
                break;

            case INPUT_CURRENT:
                inputCurrentCode = acceptedCode;
                break;

            case OUTPUT_VOLTAGE:
                outputVoltageCode = acceptedCode;
                break;

            default:
                break;
        }

        ++conversionCount;

        // End the hold interval.
        // Bottom plates stay on conversion paths
        // while the clamp and next channel settle.
        cmClk = true;
        iCtrl = true;

        advanceChannel();

        state = PREPARE;
        deadlineUs = nowUs + prepareUs();
    }

    void update(double nowUs, bool cmpHigh)
    {
        if (!initialized)
        {
            reset(nowUs);
            return;
        }

        if (nowUs < deadlineUs)
            return;

        switch (state)
        {
            case PREPARE:
                acceptedCode = 0;
                dacBits = 0;
                bitIndex = 7;

                // Top plate clamped; acquire selected input.
                cmClk = true;
                iCtrl = false;

                state = ACQUIRE;
                deadlineUs = nowUs + acquireUs();
                break;

            case ACQUIRE:
                // Release top plate first.
                // Bottom plates remain on input.
                cmClk = false;

                state = RELEASE_TOP;
                deadlineUs = nowUs + topReleaseUs();
                break;

            case RELEASE_TOP:
                // Disconnect input by selecting conversion paths.
                iCtrl = true;
                dacBits = 0;

                state = CONVERSION_SETTLE;
                deadlineUs = nowUs + conversionUs();
                break;

            case CONVERSION_SETTLE:
                startTrial(nowUs);
                break;

            case TRIAL_SETTLE:
            {
                const bool keep =
                    keepWhenCmpHigh() ? cmpHigh : !cmpHigh;

                if (keep)
                    acceptedCode = dacBits;

                dacBits = acceptedCode;

                if (bitIndex == 0)
                {
                    finishConversion(nowUs);
                }
                else
                {
                    --bitIndex;

                    state = RESTORE_SETTLE;
                    deadlineUs = nowUs + restoreUs();
                }

                break;
            }

            case RESTORE_SETTLE:
                startTrial(nowUs);
                break;

            default:
                reset(nowUs);
                break;
        }
    }
};

#endif
