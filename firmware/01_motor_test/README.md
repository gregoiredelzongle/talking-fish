# Sketch de test des moteurs

`01_motor_test.ino` pilote la carte rouge MX1508 depuis le moniteur série, pour découvrir
quel moteur fait quoi, dans quel sens et avec quelle puissance.

Le mode d'emploi complet (ouverture du poisson, câblage, vérifications, essais) est dans
le guide de montage : [étape 1](../../docs/guide-montage.md#étape-1--ouvrir-le-poisson)
et [étape 2](../../docs/guide-montage.md#étape-2--tester-les-moteurs).

## En bref

| Arduino (Mega 2560 ou Nano Every) | MX1508 |
|---|---|
| 9 | IN1 |
| 6 | IN2 |
| 5 | IN3 |
| 3 | IN4 |
| GND | « – » |

Le MX1508 est alimenté en 5 V par la carte micro-USB (chargeur), l'Arduino par le PC.
Seules les masses sont communes.

Moniteur série à **115200 baud** :

| Touche | Effet |
|---|---|
| `1` `2` `3` `4` | alimente IN1, IN2, IN3 ou IN4 pendant 1,5 s au plus |
| `a` `b` `c` `d` | cinq battements sur IN1, IN2, IN3, IN4 |
| `+` `-` | PWM plus fort / moins fort |
| `x` | arrêt |
| `?` | aide |

Le Mega 2560 est conseillé : ses connecteurs acceptent directement les câbles Dupont.
Le Nano Every convient aussi, avec les mêmes numéros de broches, mais il faut d'abord
lui souder ses barrettes.
