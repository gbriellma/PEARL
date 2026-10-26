#pragma once
// Gerado automaticamente por treinamento_base.py - NÃO EDITAR
// Checkpoint: 20261025_221334_canal0
// Entrada: float x[8] = banda_20_200Hz_dB, banda_200_800Hz_dB, banda_800_1800Hz_dB, banda_1800_3000Hz_dB, banda_3000_3800Hz_dB, rms_dB, crest_factor_dB, frac_alta_freq_dB
// DSP: fs=7812.5 Hz, janela=8192 amostras, canal ADC=0, Hann, FFT normalizada por sum(hann)
#include <stdint.h>
#include <cstdarg>
namespace Eloquent {
    namespace ML {
        namespace Port {
            class RandomForest {
                public:
                    /**
                    * Predict class for features vector
                    */
                    int predict(float *x) {
                        uint8_t votes[2] = { 0 };
                        // tree #1
                        if (x[5] <= 109.71812438964844) {
                            if (x[2] <= 92.90629196166992) {
                                votes[0] += 1;
                            }

                            else {
                                votes[1] += 1;
                            }
                        }

                        else {
                            if (x[1] <= 100.61235809326172) {
                                votes[0] += 1;
                            }

                            else {
                                if (x[7] <= -35.44786834716797) {
                                    if (x[1] <= 102.80749130249023) {
                                        votes[1] += 1;
                                    }

                                    else {
                                        votes[1] += 1;
                                    }
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        // tree #2
                        if (x[2] <= 93.7030029296875) {
                            if (x[4] <= 70.32357025146484) {
                                votes[0] += 1;
                            }

                            else {
                                votes[0] += 1;
                            }
                        }

                        else {
                            if (x[4] <= 68.00146865844727) {
                                votes[1] += 1;
                            }

                            else {
                                if (x[2] <= 94.92819213867188) {
                                    if (x[3] <= 73.05062103271484) {
                                        votes[1] += 1;
                                    }

                                    else {
                                        if (x[1] <= 100.85199737548828) {
                                            votes[1] += 1;
                                        }

                                        else {
                                            votes[1] += 1;
                                        }
                                    }
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        // tree #3
                        if (x[4] <= 69.1341781616211) {
                            if (x[2] <= 94.29011154174805) {
                                votes[0] += 1;
                            }

                            else {
                                if (x[2] <= 95.1235466003418) {
                                    votes[1] += 1;
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        else {
                            if (x[3] <= 72.38932800292969) {
                                if (x[4] <= 70.11205291748047) {
                                    votes[0] += 1;
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }

                            else {
                                if (x[2] <= 92.73323822021484) {
                                    votes[0] += 1;
                                }

                                else {
                                    if (x[0] <= 109.37047958374023) {
                                        votes[1] += 1;
                                    }

                                    else {
                                        if (x[2] <= 96.40898132324219) {
                                            votes[1] += 1;
                                        }

                                        else {
                                            votes[1] += 1;
                                        }
                                    }
                                }
                            }
                        }

                        // tree #4
                        if (x[2] <= 93.7030029296875) {
                            votes[0] += 1;
                        }

                        else {
                            if (x[4] <= 68.00146865844727) {
                                votes[1] += 1;
                            }

                            else {
                                if (x[0] <= 109.02937698364258) {
                                    votes[1] += 1;
                                }

                                else {
                                    if (x[5] <= 111.63118362426758) {
                                        votes[0] += 1;
                                    }

                                    else {
                                        votes[1] += 1;
                                    }
                                }
                            }
                        }

                        // tree #5
                        if (x[6] <= 9.252335548400879) {
                            if (x[1] <= 100.70368957519531) {
                                votes[0] += 1;
                            }

                            else {
                                if (x[2] <= 94.49377059936523) {
                                    votes[1] += 1;
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        else {
                            if (x[2] <= 93.1563835144043) {
                                votes[0] += 1;
                            }

                            else {
                                votes[1] += 1;
                            }
                        }

                        // tree #6
                        if (x[1] <= 100.62552642822266) {
                            votes[0] += 1;
                        }

                        else {
                            if (x[6] <= 8.807457447052002) {
                                if (x[5] <= 111.24378204345703) {
                                    if (x[2] <= 95.05472564697266) {
                                        votes[1] += 1;
                                    }

                                    else {
                                        votes[1] += 1;
                                    }
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }

                            else {
                                votes[1] += 1;
                            }
                        }

                        // tree #7
                        if (x[2] <= 93.7890625) {
                            if (x[3] <= 74.33415222167969) {
                                votes[0] += 1;
                            }

                            else {
                                if (x[7] <= -32.17371940612793) {
                                    votes[0] += 1;
                                }

                                else {
                                    votes[0] += 1;
                                }
                            }
                        }

                        else {
                            if (x[2] <= 94.7813949584961) {
                                if (x[5] <= 110.52229690551758) {
                                    votes[1] += 1;
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }

                            else {
                                votes[1] += 1;
                            }
                        }

                        // tree #8
                        if (x[3] <= 73.24842834472656) {
                            if (x[1] <= 101.16612243652344) {
                                votes[0] += 1;
                            }

                            else {
                                votes[1] += 1;
                            }
                        }

                        else {
                            if (x[0] <= 107.96973037719727) {
                                if (x[4] <= 68.9087905883789) {
                                    if (x[1] <= 100.48407745361328) {
                                        votes[0] += 1;
                                    }

                                    else {
                                        votes[1] += 1;
                                    }
                                }

                                else {
                                    if (x[0] <= 107.45467376708984) {
                                        if (x[5] <= 109.65450668334961) {
                                            votes[0] += 1;
                                        }

                                        else {
                                            votes[1] += 1;
                                        }
                                    }

                                    else {
                                        if (x[1] <= 100.28507614135742) {
                                            votes[0] += 1;
                                        }

                                        else {
                                            votes[1] += 1;
                                        }
                                    }
                                }
                            }

                            else {
                                if (x[2] <= 94.95206451416016) {
                                    if (x[2] <= 93.18627548217773) {
                                        votes[0] += 1;
                                    }

                                    else {
                                        votes[0] += 1;
                                    }
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        // tree #9
                        if (x[4] <= 69.12799835205078) {
                            if (x[1] <= 100.48407745361328) {
                                votes[0] += 1;
                            }

                            else {
                                if (x[5] <= 111.30525207519531) {
                                    if (x[5] <= 110.18545150756836) {
                                        votes[1] += 1;
                                    }

                                    else {
                                        votes[1] += 1;
                                    }
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        else {
                            if (x[1] <= 100.65328598022461) {
                                if (x[3] <= 73.59331893920898) {
                                    votes[0] += 1;
                                }

                                else {
                                    if (x[1] <= 96.3629379272461) {
                                        votes[0] += 1;
                                    }

                                    else {
                                        votes[0] += 1;
                                    }
                                }
                            }

                            else {
                                votes[1] += 1;
                            }
                        }

                        // tree #10
                        if (x[4] <= 69.0953369140625) {
                            if (x[1] <= 100.55507278442383) {
                                votes[0] += 1;
                            }

                            else {
                                if (x[5] <= 111.27205276489258) {
                                    if (x[3] <= 73.27118301391602) {
                                        votes[1] += 1;
                                    }

                                    else {
                                        votes[1] += 1;
                                    }
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        else {
                            if (x[5] <= 109.64907836914062) {
                                if (x[3] <= 73.45077514648438) {
                                    votes[0] += 1;
                                }

                                else {
                                    if (x[1] <= 95.91688919067383) {
                                        votes[0] += 1;
                                    }

                                    else {
                                        votes[0] += 1;
                                    }
                                }
                            }

                            else {
                                if (x[3] <= 72.49602127075195) {
                                    if (x[4] <= 69.51437759399414) {
                                        votes[0] += 1;
                                    }

                                    else {
                                        votes[0] += 1;
                                    }
                                }

                                else {
                                    if (x[6] <= 8.333093643188477) {
                                        if (x[2] <= 93.781982421875) {
                                            votes[0] += 1;
                                        }

                                        else {
                                            votes[1] += 1;
                                        }
                                    }

                                    else {
                                        if (x[0] <= 107.66411972045898) {
                                            votes[1] += 1;
                                        }

                                        else {
                                            votes[1] += 1;
                                        }
                                    }
                                }
                            }
                        }

                        // tree #11
                        if (x[1] <= 100.4408073425293) {
                            votes[0] += 1;
                        }

                        else {
                            if (x[3] <= 73.2092056274414) {
                                if (x[1] <= 101.95014953613281) {
                                    votes[1] += 1;
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }

                            else {
                                if (x[3] <= 73.5069465637207) {
                                    if (x[3] <= 73.49903106689453) {
                                        votes[1] += 1;
                                    }

                                    else {
                                        votes[1] += 1;
                                    }
                                }

                                else {
                                    votes[1] += 1;
                                }
                            }
                        }

                        // tree #12
                        if (x[1] <= 100.61235809326172) {
                            votes[0] += 1;
                        }

                        else {
                            votes[1] += 1;
                        }

                        // return argmax of votes
                        uint8_t classIdx = 0;
                        float maxVotes = votes[0];

                        for (uint8_t i = 1; i < 2; i++) {
                            if (votes[i] > maxVotes) {
                                classIdx = i;
                                maxVotes = votes[i];
                            }
                        }

                        return classIdx;
                    }

                    /**
                    * Predict readable class name
                    */
                    const char* predictLabel(float *x) {
                        return idxToLabel(predict(x));
                    }

                    /**
                    * Convert class idx to readable name
                    */
                    const char* idxToLabel(uint8_t classIdx) {
                        switch (classIdx) {
                            case 0:
                            return "Normal";
                            case 1:
                            return "Vazamento";
                            default:
                            return "Houston we have a problem";
                        }
                    }

                protected:
                };
            }
        }
    }
