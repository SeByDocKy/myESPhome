"""Plateforme number pour le composant usbuvc.

Deux catégories d'entités :

1. **downsampling** (type par défaut) — slider 1-N contrôlant le downsampling_factor
   à la volée (ne nécessite pas de caméra connectée).

2. **Contrôles UVC** (Camera Terminal + Processing Unit) — sliders dont les bornes
   min/max/step sont sondées dynamiquement via GET_MIN/GET_MAX/GET_RES après
   l'ouverture du stream. Si la caméra ne supporte pas le contrôle, l'entité
   reste inactive (aucun log d'erreur USB).

Contrôles prédéfinis (type YAML) :
  brightness, contrast, saturation, sharpness, gain,
  white_balance_temperature, backlight_compensation, gamma,
  zoom, focus, exposure_time, pan, tilt

Usage YAML :
  number:
    - platform: usbuvc
      usbuvc_id: my_webcam
      type: brightness
      name: "${name}_brightness"
      icon: "mdi:brightness-6"

    - platform: usbuvc
      usbuvc_id: my_webcam
      type: contrast
      name: "${name}_contrast"

    - platform: usbuvc
      usbuvc_id: my_webcam
      type: downsampling
      name: "${name}_downsampling"
      min_value: 1
      max_value: 5
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number
from esphome.const import CONF_ID, CONF_MIN_VALUE, CONF_MAX_VALUE, CONF_STEP, CONF_TYPE

from .. import usbuvc_ns, UsbUvcCamera

DEPENDENCIES = ["usbuvc"]

CONF_USBUVC_ID = "usbuvc_id"

UvcDownsamplingNumber = usbuvc_ns.class_(
    "UvcDownsamplingNumber", number.Number, cg.Component
)
UvcCtrlNumber = usbuvc_ns.class_(
    "UvcCtrlNumber", number.Number, cg.Component
)
UvcCtrlSource = usbuvc_ns.enum("UvcCtrlSource")

# ---------------------------------------------------------------------------
# Table des contrôles prédéfinis
# (source, selector, data_len_bytes, scale)
#
# source :  CAMERA_TERMINAL (CT) ou PROCESSING_UNIT (PU)
# selector: valeur du CS (Control Selector) UVC spec 1.5
# data_len: taille du payload en octets (1, 2 ou 4)
# scale   : diviseur pour convertir raw → valeur affichée (1 = pas de division)
#
# Références : USB Video Class 1.5 Specification
#   Camera Terminal Controls : table 4-70
#   Processing Unit Controls : table 4-85
# ---------------------------------------------------------------------------
_CT = "CAMERA_TERMINAL"
_PU = "PROCESSING_UNIT"

UVC_CONTROLS = {
    # Processing Unit controls
    "backlight_compensation":      (_PU, 0x01, 2, 1),
    "brightness":                  (_PU, 0x02, 2, 1),
    "contrast":                    (_PU, 0x03, 2, 1),
    "gain":                        (_PU, 0x04, 2, 1),
    "power_line_frequency":        (_PU, 0x05, 1, 1),
    "hue":                         (_PU, 0x06, 2, 1),  # PU_HUE_CONTROL
    "saturation":                  (_PU, 0x07, 2, 1),  # PU_SATURATION_CONTROL
    "sharpness":                   (_PU, 0x08, 2, 1),  # PU_SHARPNESS_CONTROL
    "gamma":                       (_PU, 0x09, 2, 1),  # PU_GAMMA_CONTROL
    "white_balance_temperature":   (_PU, 0x0A, 2, 1),
    # Camera Terminal controls
    "zoom":                        (_CT, 0x0B, 2, 1),  # CT_ZOOM_ABSOLUTE_CONTROL
    "focus":                       (_CT, 0x06, 2, 1),  # CT_FOCUS_ABSOLUTE_CONTROL
    "exposure_time":               (_CT, 0x11, 4, 1),  # CT_EXPOSURE_TIME_ABSOLUTE_CONTROL (×0.0001s)
    "pan":                         (_CT, 0x0D, 4, 1),  # CT_PANTILT_ABSOLUTE_CONTROL (pan)
    "tilt":                        (_CT, 0x0E, 4, 1),  # CT_PANTILT_ABSOLUTE_CONTROL (tilt)
    "iris":                        (_CT, 0x09, 2, 1),  # CT_IRIS_ABSOLUTE_CONTROL
    "roll":                        (_CT, 0x10, 2, 1),  # CT_ROLL_ABSOLUTE_CONTROL
}

CTRL_TYPE_ENUM = {k: k for k in list(UVC_CONTROLS.keys()) + ["downsampling"]}

# ---------------------------------------------------------------------------
# Schema commun
# ---------------------------------------------------------------------------
CONFIG_SCHEMA = cv.typed_schema(
    {
        **{
            ctrl: number.number_schema(UvcCtrlNumber).extend(
                {
                    cv.GenerateID(): cv.declare_id(UvcCtrlNumber),
                    cv.Required(CONF_USBUVC_ID): cv.use_id(UsbUvcCamera),
                    # min/max/step lus dynamiquement depuis la caméra ;
                    # on peut les forcer ici pour des caméras non-standard
                    cv.Optional(CONF_MIN_VALUE): cv.float_,
                    cv.Optional(CONF_MAX_VALUE): cv.float_,
                    cv.Optional(CONF_STEP):      cv.positive_float,
                }
            ).extend(cv.COMPONENT_SCHEMA)
            for ctrl in UVC_CONTROLS
        },
        "downsampling": number.number_schema(UvcDownsamplingNumber).extend(
            {
                cv.GenerateID(): cv.declare_id(UvcDownsamplingNumber),
                cv.Required(CONF_USBUVC_ID): cv.use_id(UsbUvcCamera),
                cv.Optional(CONF_MIN_VALUE, default=1): cv.int_range(min=1, max=60),
                cv.Optional(CONF_MAX_VALUE, default=5): cv.int_range(min=1, max=60),
                cv.Optional(CONF_STEP, default=1): cv.positive_float,
            }
        ).extend(cv.COMPONENT_SCHEMA),
    },
    key=CONF_TYPE,
    default_type="downsampling",
)


async def to_code(config):
    ctrl_type = config[CONF_TYPE]
    parent = await cg.get_variable(config[CONF_USBUVC_ID])

    if ctrl_type == "downsampling":
        var = cg.new_Pvariable(config[CONF_ID])
        await cg.register_component(var, config)
        await number.register_number(
            var,
            config,
            min_value=config[CONF_MIN_VALUE],
            max_value=config[CONF_MAX_VALUE],
            step=config[CONF_STEP],
        )
        cg.add(var.traits.set_mode(number.number_ns.NUMBER_MODE_SLIDER))
        cg.add(parent.set_downsampling_number(var))

    else:
        # Contrôle UVC
        source_str, selector, data_len, scale = UVC_CONTROLS[ctrl_type]
        source_enum = getattr(UvcCtrlSource, source_str)

        var = cg.new_Pvariable(config[CONF_ID])
        await cg.register_component(var, config)

        # min/max/step : valeurs de fallback statiques si l'utilisateur les force ;
        # sinon ils seront écrasés par setup_from_stream() au runtime.
        fmin  = config.get(CONF_MIN_VALUE, 0.0)
        fmax  = config.get(CONF_MAX_VALUE, 100.0)
        fstep = config.get(CONF_STEP, 1.0)
        await number.register_number(var, config, min_value=fmin, max_value=fmax, step=fstep)
        cg.add(var.traits.set_mode(number.number_ns.NUMBER_MODE_SLIDER))

        cg.add(var.set_ctrl(source_enum, selector, data_len, scale))
        cg.add(parent.register_uvc_ctrl_number(var))
